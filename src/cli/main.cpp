// The app's agent and analyzers without the app, for evaluation scripts and debugging.
//
//   editor-cli agent < request.json    runs the agent on a project
//   editor-cli analyze <media file>    builds a media file's footage index
//   editor-cli retakes < index.json    finds repeated lines in what `analyze` printed
//   editor-cli make <media file> <recipe> <start ms> <end ms> <folder>
//                                      makes a file from an original, as the app does
//
// Each writes one JSON object to standard output. Configuration comes from the environment, with
// the names in .env.example. Formats: src/cli/AGENTS.md.
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <rfl/json.hpp>
#include <string>
#include <vector>

#include "agent/agent_loop.hpp"
#include "agent/prompts/revise_prompt.hpp"
#include "analysis/analyze.hpp"
#include "document/document_json.hpp"
#include "footage/retakes.hpp"
#include "media/frames.hpp"
#include "model/claude_client.hpp"
#include "operations/ids.hpp"
#include "processing/made_files.hpp"
#include "processing/smooth_motion.hpp"

extern "C" {
#include <libavutil/log.h>
}
#include <whisper.h>

namespace editor::cli {

struct AgentRequest {
  std::string prompt;
  /// Instead of `prompt`: revises an earlier proposal.
  std::optional<ReviseRequest> revise;
  rfl::Generic document;
  std::vector<AssetInfo> assets;
  /// Asset id to its index, in the format `analyze` writes.
  std::map<std::string, FootageLayers> footage;
  /// Asset id to its media file. Given, the agent may look at frames.
  std::optional<std::map<std::string, std::string>> media;
  AgentMode mode = AgentMode::apply;
  int max_llm_calls = AgentOptions().max_llm_calls;
  int max_view_calls = 6;
  double timeout_s = 300;
  /// What the user wrote about the whole project.
  std::string brief;
  /// Whether the agent gets a round to fix mistakes that the app finds.
  bool review = true;
};

struct AgentError {
  std::string code;
  std::string message;
  std::optional<std::string> last_message;
};

struct AgentAnswer {
  bool ok = false;
  std::optional<AgentError> error;
  std::string reply;
  rfl::Generic document;
  std::vector<AppliedOperation> operations;
  int llm_calls = 0;
  TokenUsage usage;
  std::vector<rfl::Generic> looked_at;
  std::vector<EditIssue> issues;
  bool reviewed = false;
};

struct AnalyzeAnswer {
  MediaFacts facts;
  FootageLayers layers;
};

namespace {

std::string setting(const char* name, const std::string& fallback) {
  const char* value = std::getenv(name);
  return value && *value ? value : fallback;
}

std::unique_ptr<LlmClient> client(const char* model_setting, const char* default_model) {
  return make_client({.base_url = setting("NRP_BASE_URL", "https://api.anthropic.com/v1"),
                      .token = setting("NRP_API_KEY", ""),
                      .model = setting(model_setting, default_model)});
}

rfl::Generic document_json(const ProjectDocument& document) {
  return rfl::json::read<rfl::Generic>(write_document(document)).value();
}

AgentAnswer answer(bool ok, AgentResult result) {
  return {.ok = ok,
          .reply = std::move(result.reply),
          .document = document_json(result.document),
          .operations = std::move(result.operations),
          .llm_calls = result.llm_calls,
          .usage = result.usage,
          .looked_at = std::move(result.looked_at),
          .issues = std::move(result.issues),
          .reviewed = result.reviewed};
}

std::string run_agent_command(const std::string& input) {
  auto request = rfl::json::read<AgentRequest, rfl::DefaultIfMissing>(input).value();
  const auto document = parse_document(rfl::json::write(request.document)).value();

  PerceptionContext perception{.view_calls_left = request.max_view_calls};
  for (const AssetInfo& asset : request.assets) {
    perception.footage[asset.id] = {asset.original_filename, request.footage[asset.id]};
  }
  std::optional<AssetFrames> frames;
  if (request.media) {
    frames.emplace(
        std::map<std::string, std::filesystem::path>(request.media->begin(), request.media->end()));
    perception.frames = &*frames;
  }

  const std::unique_ptr<LlmClient> llm = client("LLM_AGENT_MODEL", "claude-sonnet-5-6");
  const std::string prompt = request.revise ? build_revise_prompt(*request.revise) : request.prompt;
  AgentAnswer result;
  try {
    result = answer(true, run_agent(prompt, document,
                                    {.assets = std::move(request.assets),
                                     .new_id = new_uuid,
                                     .can_smooth_motion = can_smooth_motion()},
                                    *llm, perception,
                                    {.mode = request.mode,
                                     .max_llm_calls = request.max_llm_calls,
                                     .timeout = std::chrono::milliseconds(
                                         static_cast<std::int64_t>(request.timeout_s * 1000)),
                                     .brief = request.brief,
                                     .review = request.review}));
  } catch (const AgentFailed& failed) {
    result = answer(false, failed.so_far);
    result.error = AgentError{rfl::enum_to_string(failed.code), failed.what(), failed.last_message};
  }
  return rfl::json::write(result);
}

std::string run_analyze_command(const std::filesystem::path& path) {
  const std::string model = setting("WHISPER_CPP_MODEL", "");
  const std::string vad_model = setting("WHISPER_CPP_VAD_MODEL", "");
  std::optional<Transcriber> transcriber;
  if (!model.empty() && !vad_model.empty()) transcriber.emplace(model, vad_model);
  const std::unique_ptr<LlmClient> vision = client("LLM_VISION_MODEL", "claude-haiku-5-5");
  const bool online = !setting("NRP_API_KEY", "").empty();

  AnalyzeAnswer result{.facts = probe(path)};
  result.layers = analyze(path, result.facts,
                          {.transcriber = transcriber ? &*transcriber : nullptr,
                           .vision = online ? vision.get() : nullptr});
  return rfl::json::write(result);
}

struct RetakesAnswer {
  std::vector<RetakeGroup> groups;
  std::size_t total = 0;
};

/// The whole file on an empty timeline.
std::string run_retakes_command(const std::string& input) {
  const auto index = rfl::json::read<AnalyzeAnswer, rfl::DefaultIfMissing>(input).value();
  VideoTrack track;
  track.clips = std::vector<Clip>{{.id = "clip",
                                   .asset_id = "file",
                                   .timeline_start_ms = 0,
                                   .source_in_ms = 0,
                                   .source_out_ms = index.facts.duration_ms}};
  RetakesAnswer answer{
      .groups = find_retakes(track, map_to_timeline(track, {{"file", {"file", index.layers}}}))};
  answer.total = answer.groups.size();
  return rfl::json::write(answer);
}

struct MakeAnswer {
  std::string path;
  Ms starts_at_ms = 0;
  double seconds = 0;
  std::uintmax_t bytes = 0;
};

std::string run_make_command(const std::vector<std::string>& arguments) {
  const MadeRequest request{.original = arguments[1],
                            .recipe = arguments[2],
                            .kind = arguments[2].starts_with("voice=")   ? MadeKind::sound
                                    : arguments[2].ends_with("person=1") ? MadeKind::person
                                                                         : MadeKind::picture,
                            .range = {std::stoll(arguments[3]), std::stoll(arguments[4])}};
  MadeCache cache(arguments[5]);
  const auto start = std::chrono::steady_clock::now();
  cache.make(request, [](double) { return true; });
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
  const MadeFile made = cache.find(request).value();
  return rfl::json::write(MakeAnswer{.path = made.path.string(),
                                     .starts_at_ms = made.starts_at_ms,
                                     .seconds = took.count(),
                                     .bytes = std::filesystem::file_size(made.path)});
}

int run(const std::vector<std::string>& arguments) {
  av_log_set_level(AV_LOG_QUIET);
  whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
  if (arguments.size() == 1 && arguments[0] == "agent") {
    const std::string input(std::istreambuf_iterator<char>(std::cin), {});
    std::cout << run_agent_command(input) << "\n";
    return 0;
  }
  if (arguments.size() == 2 && arguments[0] == "analyze") {
    std::cout << run_analyze_command(arguments[1]) << "\n";
    return 0;
  }
  if (arguments.size() == 1 && arguments[0] == "retakes") {
    const std::string input(std::istreambuf_iterator<char>(std::cin), {});
    std::cout << run_retakes_command(input) << "\n";
    return 0;
  }
  if (arguments.size() == 6 && arguments[0] == "make") {
    std::cout << run_make_command(arguments) << "\n";
    return 0;
  }
  std::cerr << "usage: editor-cli agent < request.json\n"
               "       editor-cli analyze <media file>\n"
               "       editor-cli retakes < index.json\n"
               "       editor-cli make <media file> <recipe> <start ms> <end ms> <folder>\n";
  return 2;
}

}  // namespace
}  // namespace editor::cli

int main(int count, char** arguments) {
  try {
    return editor::cli::run({arguments + 1, arguments + count});
  } catch (const std::exception& error) {
    std::cerr << "editor-cli: " << error.what() << "\n";
    return 1;
  }
}

#include "processing/made_files.hpp"

#include <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <vector>

#include "media/media_file.hpp"
#include "processing/person.hpp"
#include "processing/picture_maker.hpp"
#include "processing/voice.hpp"

namespace editor {
namespace {

namespace fs = std::filesystem;

/// Raise one when its results change; files made with the old one aren't found any more.
constexpr int kEncoding = 1;
const std::map<std::string, int>& versions() {
  static const std::map<std::string, int> all = {{"deinterlace", 1}, {"noise", 1}, {"stabilise", 1},
                                                 {"smooth", 1},      {"voice", 1}, {"person", 1}};
  return all;
}

std::string version_of(const std::string& recipe) {
  std::string text = std::to_string(kEncoding);
  for (const auto& [step, version] : versions()) {
    if ((";" + recipe).find(";" + step) != std::string::npos) text += "." + std::to_string(version);
  }
  return text;
}

const char* kind_name(MadeKind kind) {
  return kind == MadeKind::sound ? "sound " : kind == MadeKind::person ? "person " : "picture ";
}

std::string sha256(const std::string& bytes) {
  std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> digest{};
  CC_SHA256(bytes.data(), static_cast<CC_LONG>(bytes.size()), digest.data());
  std::string hex;
  for (const unsigned char byte : digest) {
    constexpr const char* kDigits = "0123456789abcdef";
    hex += {kDigits[byte >> 4], kDigits[byte & 15]};
  }
  return hex;
}

/// The size, the time of the last change, and the first and last 64 KB.
std::string digest_of(const fs::path& path, std::uintmax_t size, fs::file_time_type changed) {
  constexpr std::uintmax_t kPart = 65'536;
  std::ifstream in(path, std::ios::binary);
  if (!in) throw MediaError("the file can't be read");
  std::string bytes(static_cast<std::size_t>(std::min(size, kPart)), '\0');
  in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  std::string end = bytes;
  in.seekg(static_cast<std::streamoff>(size - bytes.size()));
  in.read(end.data(), static_cast<std::streamsize>(end.size()));
  if (!in) throw MediaError("the file can't be read");
  return sha256(std::to_string(size) + " " +
                std::to_string(static_cast<std::int64_t>(changed.time_since_epoch().count())) +
                "\n" + bytes + end);
}

constexpr std::string_view kNobody = ".nobody";

/// "<name>.<starts_at_ms>.<ending>", or with ".nobody" before the ending, as its name and the file;
/// nothing for another file.
std::optional<std::pair<std::string, MadeFile>> read_name(const fs::path& path) {
  if (path.extension() != ".mp4" && path.extension() != ".m4a") return std::nullopt;
  std::string stem = path.stem().string();
  const bool nobody = stem.ends_with(kNobody);
  if (nobody) stem.resize(stem.size() - kNobody.size());
  const std::size_t dot = stem.find('.');
  if (dot == std::string::npos) return std::nullopt;
  Ms at = 0;
  const char* end = stem.data() + stem.size();
  if (std::from_chars(stem.data() + dot + 1, end, at).ptr != end) return std::nullopt;
  return std::pair(stem.substr(0, dot),
                   MadeFile{.path = path, .starts_at_ms = at, .nobody = nobody});
}

/// How much room the file will take at most, by what the pictures need at 1080p and 4K.
std::uintmax_t expected_bytes(const MadeRequest& request) {
  const double seconds = static_cast<double>(request.range.end_ms - request.range.start_ms) / 1000;
  if (request.kind == MadeKind::sound) return static_cast<std::uintmax_t>(seconds * 300'000);
  if (request.kind == MadeKind::person) {
    return static_cast<std::uintmax_t>(seconds * kOutlineBytesPerSecond);
  }
  const MediaFacts facts = probe(request.original);
  const double of_4k = static_cast<double>(facts.width) * facts.height / (3840.0 * 2160);
  return static_cast<std::uintmax_t>(seconds * 30'000'000 * of_4k);
}

void check_room(const fs::path& folder, const MadeRequest& request) {
  std::error_code unknown;
  const fs::space_info space = fs::space(folder, unknown);
  const std::uintmax_t needed = 2 * expected_bytes(request);
  if (unknown || space.available >= needed) return;
  throw MediaError("there isn't enough free space on the disk; it needs " +
                   std::to_string(needed / 1'000'000'000 + 1) + " GB");
}

}  // namespace

std::optional<MadeRequest> picture_of(const MadeRequest& outline) {
  const std::size_t end = outline.recipe.rfind(";person=");
  if (end == std::string::npos) return std::nullopt;
  return MadeRequest{outline.original, outline.recipe.substr(0, end), MadeKind::picture,
                     outline.range};
}

MadeCache::MadeCache(fs::path folder) : folder_(std::move(folder)) {
  std::error_code ignored;
  fs::create_directories(folder_, ignored);
  for (const auto& entry : fs::directory_iterator(folder_, ignored)) {
    if (const auto known = read_name(entry.path())) made_[known->first] = known->second;
  }
}

std::optional<std::string> MadeCache::name(const MadeRequest& request) const {
  std::error_code gone;
  const std::uintmax_t size = fs::file_size(request.original, gone);
  const fs::file_time_type changed = fs::last_write_time(request.original, gone);
  if (gone) return std::nullopt;
  std::string digest;
  {
    const std::scoped_lock lock(mutex_);
    const auto known = originals_.find(request.original);
    if (known == originals_.end() || known->second.size != size ||
        known->second.changed != changed) {
      return std::nullopt;
    }
    digest = known->second.digest;
  }
  return sha256(digest + "\n" + kind_name(request.kind) + request.recipe + "\n" +
                std::to_string(request.range.start_ms) + "-" +
                std::to_string(request.range.end_ms) + "\n" + version_of(request.recipe));
}

std::optional<MadeFile> MadeCache::find(const MadeRequest& request) const {
  const auto wanted = name(request);
  if (!wanted) return std::nullopt;
  const std::scoped_lock lock(mutex_);
  const auto found = made_.find(*wanted);
  if (found == made_.end()) return std::nullopt;
  std::error_code gone;
  fs::last_write_time(found->second.path, fs::file_time_type::clock::now(), gone);
  return gone ? std::nullopt : std::optional(found->second);
}

void MadeCache::learn(const fs::path& original) {
  std::error_code gone;
  const std::uintmax_t size = fs::file_size(original, gone);
  const fs::file_time_type changed = fs::last_write_time(original, gone);
  if (gone) throw MediaError("the file is missing");
  {
    const std::scoped_lock lock(mutex_);
    const auto known = originals_.find(original);
    if (known != originals_.end() && known->second.size == size &&
        known->second.changed == changed) {
      return;
    }
  }
  std::string digest = digest_of(original, size, changed);
  const std::scoped_lock lock(mutex_);
  originals_[original] = {size, changed, std::move(digest)};
}

bool MadeCache::make(const MadeRequest& request, const std::function<bool(double)>& on_progress) {
  learn(request.original);
  if (find(request)) return true;
  const auto wanted = name(request);
  if (!wanted) throw MediaError("the file has just been changed");
  std::error_code ignored;
  fs::create_directories(folder_, ignored);
  check_room(folder_, request);

  std::optional<MadeFile> from;
  if (const auto picture = picture_of(request)) {
    from = find(*picture);
    if (!from) throw MediaError("the picture isn't ready");
  }

  const fs::path part = folder_ / (*wanted + ".part");
  std::optional<Ms> starts_at;
  bool nobody = false;
  try {
    if (request.kind == MadeKind::person) {
      const auto outline =
          make_person(from ? from->path : request.original,
                      from ? std::nullopt : std::optional(request.range), part, on_progress);
      if (outline) {
        starts_at = from ? from->starts_at_ms : outline->starts_at_ms;
        nobody = outline->nobody;
      }
    } else if (request.kind == MadeKind::sound) {
      starts_at = make_sound(request.original, request.recipe, request.range, part, on_progress);
    } else {
      starts_at = make_picture(request.original, request.recipe, request.range, part, on_progress);
    }
  } catch (...) {
    fs::remove(part, ignored);
    throw;
  }
  if (!starts_at) {
    fs::remove(part, ignored);
    return false;
  }
  const fs::path path =
      folder_ / (*wanted + "." + std::to_string(*starts_at) + (nobody ? kNobody.data() : "") +
                 (request.kind == MadeKind::sound ? ".m4a" : ".mp4"));
  std::error_code failed;
  fs::rename(part, path, failed);
  if (failed) {
    fs::remove(part, ignored);
    throw MediaError("the file could not be saved");
  }
  const std::scoped_lock lock(mutex_);
  made_[*wanted] = {.path = path, .starts_at_ms = *starts_at, .nobody = nobody};
  return true;
}

void MadeCache::trim(std::uintmax_t bytes, const std::set<fs::path>& keep) {
  struct Entry {
    fs::path path;
    std::uintmax_t size = 0;
    fs::file_time_type used;
  };
  const auto now = fs::file_time_type::clock::now();
  std::vector<Entry> entries;
  std::uintmax_t total = 0;
  std::error_code gone;
  for (const auto& file : fs::directory_iterator(folder_, gone)) {
    std::error_code skipped;
    Entry entry{file.path(), file.file_size(skipped), file.last_write_time(skipped)};
    if (skipped) continue;
    // What is left of a crash. A newer one may be written right now.
    if (entry.path.extension() == ".part" && now - entry.used > std::chrono::hours(24)) {
      fs::remove(entry.path, skipped);
    }
    if (!read_name(entry.path)) continue;
    total += entry.size;
    if (!keep.contains(entry.path)) entries.push_back(std::move(entry));
  }
  std::ranges::sort(entries, {}, &Entry::used);
  for (const Entry& entry : entries) {
    if (total <= bytes) return;
    std::error_code failed;
    if (!fs::remove(entry.path, failed)) continue;
    total -= entry.size;
    const std::scoped_lock lock(mutex_);
    made_.erase(read_name(entry.path)->first);
  }
}

std::uintmax_t MadeCache::size() const {
  std::uintmax_t total = 0;
  std::error_code gone;
  for (const auto& file : fs::directory_iterator(folder_, gone)) {
    std::error_code skipped;
    const std::uintmax_t size = file.file_size(skipped);
    if (!skipped) total += size;
  }
  return total;
}

}  // namespace editor

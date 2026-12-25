#include "agent/edit_review.hpp"

#include <algorithm>
#include <cstdlib>

#include "document/document_json.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxListedIssues = 20;
/// How much a review may change the project's length, beyond the length of what it was shown.
constexpr Ms kReviewSlack = 2'000;

}  // namespace

std::string review_request(const std::vector<EditIssue>& issues) {
  std::string text = "Automatic check of your edit. It found:\n";
  for (std::size_t i = 0; i < std::min(issues.size(), kMaxListedIssues); ++i) {
    text += "- " + issues[i].message + "\n";
  }
  return text +
         "Fix what is a mistake. Leave what the user asked for. Then reply again with the complete "
         "summary of everything you changed, and say why you left anything.";
}

bool is_worse(const AgentResult& reviewed, const AgentResult& before,
              const ProjectDocument& original) {
  if (reviewed.issues.size() > before.issues.size()) return true;
  if (write_document(reviewed.document) == write_document(original)) return true;
  Ms allowed = kReviewSlack;
  for (const EditIssue& issue : before.issues) allowed += issue.end_ms - issue.start_ms;
  return std::abs(duration_ms(reviewed.document) - duration_ms(before.document)) > allowed;
}

}  // namespace editor

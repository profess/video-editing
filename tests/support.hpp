// Shared by the test suites: reading JSON fixtures and building documents and contexts.
#pragma once

#include <gtest/gtest.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <rfl/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>

#include "document/document_json.hpp"
#include "operations/registry.hpp"

inline std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path);
  if (!in) throw std::runtime_error("cannot read " + path.string());
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

inline nlohmann::ordered_json read_ordered_json(const std::filesystem::path& path) {
  return nlohmann::ordered_json::parse(read_file(path));
}

inline nlohmann::json read_json(const std::filesystem::path& path) {
  return nlohmann::json::parse(read_file(path));
}

/// GoogleTest names allow only letters, digits and underscores.
template <class Case>
std::string test_name(const testing::TestParamInfo<Case>& info) {
  std::string name = info.param.name;
  for (char& c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
  }
  return name;
}

template <class Json>
rfl::Generic generic(const Json& value) {
  return rfl::json::read<rfl::Generic>(value.dump()).value();
}

inline nlohmann::json to_json(const rfl::Generic& value) {
  return nlohmann::json::parse(rfl::json::write(value));
}

inline editor::ProjectDocument parse(const nlohmann::json& document) {
  return editor::parse_document(document.dump()).value();
}

/// Assets by id, with the fields of the web app's AssetInfo, and new ids "n1", "n2", ....
template <class Json>
editor::EditContext make_context(const Json& assets) {
  editor::EditContext context;
  for (const auto& [id, facts] : assets.items()) {
    context.assets.push_back({.id = id,
                              .duration_ms = facts.at("duration_ms"),
                              .width = facts.at("width"),
                              .height = facts.at("height"),
                              .fps_num = facts.at("fps_num"),
                              .fps_den = facts.at("fps_den"),
                              .has_audio = facts.at("has_audio"),
                              .original_filename = facts.value("original_filename", ""),
                              .has_video = facts.value("has_video", true),
                              .is_still = facts.value("is_still", false),
                              .transparent_permille = facts.value("transparent_permille", 0)});
  }
  context.new_id = [count = std::make_shared<int>(0)] { return "n" + std::to_string(++*count); };
  return context;
}

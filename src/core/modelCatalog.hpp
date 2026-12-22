// Copyright (C) 2026 Jörg Kunze
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Mesharet.
//
// Mesharet is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Mesharet is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mesharet::core {

enum class ModelRole {
    transcription,
    revision,
};

[[nodiscard]] std::string_view modelRoleLabel(ModelRole role) noexcept;

// Internal Mesharet catalog identifiers used by modes and user overrides.
// Concrete provider model IDs are mapped exclusively in src/core/modelCatalog.cpp.
namespace catalogModelIds {
inline constexpr std::string_view standardTranscription = "standardTranscription";
inline constexpr std::string_view standardRevision = "standardRevision";
inline constexpr std::string_view editorialRevision = "editorialRevision";
} // namespace catalogModelIds

struct CatalogModel {
    std::string id;
    ModelRole role{ModelRole::transcription};
    std::string provider;
    std::string providerModelId;
    std::string displayName;
    std::string description;
    std::string reasoningEffort;
    bool requiresApiKey{true};
};

[[nodiscard]] const std::vector<CatalogModel>& builtInModelCatalog();
[[nodiscard]] std::optional<CatalogModel> findCatalogModel(std::string_view id);
[[nodiscard]] std::expected<CatalogModel, std::string> resolveCatalogModel(std::string_view id);

} // namespace mesharet::core

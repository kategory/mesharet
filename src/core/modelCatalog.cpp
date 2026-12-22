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

#include "core/modelCatalog.hpp"

namespace mesharet::core {

std::string_view modelRoleLabel(ModelRole role) noexcept {
    switch (role) {
    case ModelRole::transcription:
        return "Transcription (STT)";
    case ModelRole::revision:
        return "Revision (LLM)";
    }
    return "Transcription (STT)";
}

const std::vector<CatalogModel>& builtInModelCatalog() {
    // Single source of truth for concrete provider model identifiers and intrinsic defaults.
    // Upgrading a provider model version requires editing only this table.
    static const std::vector<CatalogModel> catalog = {
        CatalogModel{
            .id = std::string{catalogModelIds::standardTranscription},
            .role = ModelRole::transcription,
            .provider = "Mistral",
            .providerModelId = "voxtral-mini-transcribe-3-0",
            .displayName = "Standard Transcription",
            .description = "Low-latency multilingual speech-to-text transcription.",
            .reasoningEffort = {},
            .requiresApiKey = true,
        },
        CatalogModel{
            .id = std::string{catalogModelIds::standardRevision},
            .role = ModelRole::revision,
            .provider = "Mistral",
            .providerModelId = "mistral-small-2603",
            .displayName = "Standard Revision",
            .description = "Fast revision LLM with reasoning disabled for everyday copy editing, "
                           "command-line formatting, and prompt distillation.",
            .reasoningEffort = "none",
            .requiresApiKey = true,
        },
        CatalogModel{
            .id = std::string{catalogModelIds::editorialRevision},
            .role = ModelRole::revision,
            .provider = "Mistral",
            .providerModelId = "mistral-large-4-0",
            .displayName = "Editorial Revision",
            .description = "High-capability LLM with low reasoning effort for substantive "
                           "rewriting, spoken meta-instructions, and fact-checking.",
            .reasoningEffort = "low",
            .requiresApiKey = true,
        },
    };
    return catalog;
}

std::optional<CatalogModel> findCatalogModel(std::string_view id) {
    for (const auto& entry : builtInModelCatalog()) {
        if (entry.id == id) {
            return entry;
        }
    }
    return std::nullopt;
}

std::expected<CatalogModel, std::string> resolveCatalogModel(std::string_view id) {
    if (const auto found = findCatalogModel(id); found.has_value()) {
        return *found;
    }
    return std::unexpected("Unknown model catalog entry: '" + std::string{id} + "'");
}

} // namespace mesharet::core

#pragma once

#include "content/content.hpp"

#include <spdlog/fmt/fmt.h>

#include <cmath>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <vector>

namespace forgeexten::runtime {

// Appends a sentence about an entity of `type`, with its i-th field read from
// `value(i, ref)`. Used by the game, and by a client that is told the values.
template <class Value>
void write_sentence(const content::Content &content,
                    const content::Sentence &sentence, std::uint32_t type,
                    Value value, fmt::memory_buffer &out) {
    const auto text = [&](std::string_view part) {
        out.append(part.data(), part.data() + part.size());
    };
    const std::vector<content::FieldRef> &refs = sentence.refs[type];
    for (std::size_t i = 0; i < refs.size(); ++i) {
        text(sentence.texts[i]);
        const content::Field &field =
            content.components[refs[i].component].fields[refs[i].field];
        const float read = value(i, refs[i]);
        if (field.type == content::FieldType::text) {
            // a number from elsewhere may name no text
            if (read >= 0.0f &&
                read < static_cast<float>(content.texts.size())) {
                text(content.texts[static_cast<std::size_t>(read)]);
            }
        } else if (field.type == content::FieldType::boolean) {
            text(read != 0.0f ? "true" : "false");
        } else {
            // whole numbers: an age of 47.9 is 47
            const float shown = sentence.percent[i] != 0 ? read * 100.0f : read;
            fmt::format_to(std::back_inserter(out), "{:.0f}",
                           std::trunc(shown));
        }
    }
    text(sentence.texts.back());
}

// What of a field's value can be seen in its sentence: two values that give
// the same here are written the same.
inline float shown_value(const content::Content &content,
                         const content::Sentence &sentence, std::size_t i,
                         content::FieldRef ref, float value) {
    const content::FieldType type =
        content.components[ref.component].fields[ref.field].type;
    if (type == content::FieldType::boolean) {
        return value != 0.0f ? 1.0f : 0.0f;
    }
    if (type == content::FieldType::text) {
        return value;
    }
    return std::trunc(sentence.percent[i] != 0 ? value * 100.0f : value);
}

} // namespace forgeexten::runtime

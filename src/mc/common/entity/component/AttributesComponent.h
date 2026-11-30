#pragma once
#include <unordered_map>
#include <mc/common/world/Attribute.h>
#include <optional>
#include <stdexcept>

namespace SDK {
    class BaseAttributeMap {
        std::vector<uint32_t> ids;
        std::vector<AttributeInstance> instances;
        char pad[0x20];

        struct AttributeResult { // Made up
            std::vector<uint32_t>::iterator id;
            std::vector<AttributeInstance>::iterator instance;
        };

    public:
        AttributeInstance* getInstance(unsigned int id) {
            // 1.26.6x stores the map as a brstd::flat_map with a key vector at
            // +0x00 and a value vector at +0x18. AttributeInstance has no
            // stable sizeof here, so indexing std::vector<AttributeInstance>
            // either fails the size check or lands on the wrong element. Walk
            // the vectors' raw pointers and derive the real stride instead.
            struct RawVector {
                uintptr_t begin;
                uintptr_t end;
                uintptr_t capacity;
            };

            const auto& rawIds = *reinterpret_cast<const RawVector*>(&ids);
            const auto& rawInstances = *reinterpret_cast<const RawVector*>(&instances);
            if (!rawIds.begin || !rawInstances.begin || rawIds.end <= rawIds.begin) return nullptr;

            const auto count = (rawIds.end - rawIds.begin) / sizeof(uint32_t);
            if (count == 0 || count > 256 || rawInstances.end <= rawInstances.begin) return nullptr;

            const auto stride = (rawInstances.end - rawInstances.begin) / count;
            // AttributeInstance is at least as large as its value field at
            // +0x7C; a smaller stride would mean the vector layout changed
            // again and indexing it would be unsafe.
            if (stride < 0x80 || stride > 0x400) return nullptr;

            const auto* idsPtr = reinterpret_cast<const uint32_t*>(rawIds.begin);
            for (size_t i = 0; i < count; i++) {
                if (idsPtr[i] == id) {
                    return reinterpret_cast<AttributeInstance*>(rawInstances.begin + i * stride);
                }
            }

            return nullptr;
        }
    };

    struct AttributesComponent : IEntityComponent {
        static constexpr uint32_t type_hash = 0xFD3B0613;

        BaseAttributeMap baseAttributes {};
    };
}

#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include "mc/common/util/BasicDataOutput.h"
#include "mc/common/util/BasicPrintStream.h"

namespace SDK {
    class IDataInput;

    // Layout view of Minecraft's Tag class.
    //
    // The eleven slots below are the order the game's objects really use. That
    // order matters more than anything else in this file: every call through a
    // Tag* is an index into the object's own vtable, so a missing or reordered
    // virtual silently calls a different function. The one that used to be
    // missing here was print(BasicPrintStream&): without it, copy() sat at slot
    // 8 and hash() at 9, while the game has them at 9 and 10.
    //
    // The function bodies are placeholders and never run. These classes are
    // views over live game memory: there is no Tag object in this DLL. Do not
    // construct, copy or destroy one, and do not rely on sizeof() except where
    // a static_assert below pins it.
    class Tag {
    public:
        enum class Type : uint8_t {
            End         = 0x0,
            Byte        = 0x1,
            Short       = 0x2,
            Int         = 0x3,
            Int64       = 0x4,
            Float       = 0x5,
            Double      = 0x6,
            ByteArray   = 0x7,
            String      = 0x8,
            List        = 0x9,
            Compound    = 0xA,
            IntArray    = 0xB,
            NumTagTypes = 0xC,
        };

        virtual ~Tag() = default;
        virtual void deleteChildren() {}
        virtual void write(BasicDataOutput&) const {}
        virtual void load(IDataInput&) {}
        virtual std::string toString() const { return {}; }
        virtual Type getId() const { return Type::End; }
        virtual bool equals(Tag const&) const { return false; }
        virtual void print(BasicPrintStream&) const {}
        virtual void print(std::string const&, BasicPrintStream&) const {}
        virtual std::unique_ptr<Tag> copy() const { return nullptr; }
        virtual uint64_t hash() const { return 0; }
    };

    static_assert(sizeof(Tag) == 0x08, "Tag is a vtable pointer and nothing else");
}

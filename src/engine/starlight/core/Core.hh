#pragma once

#include <kcore/Core.hh>
#include <kcore/Log.hh>

namespace sl {

namespace log = kc::log;

using kc::Byte;
using kc::Bytes;
using kc::BytesView;
using kc::CBytesView;
using kc::f32;
using kc::f64;
using kc::i16;
using kc::i32;
using kc::i64;
using kc::i8;
using kc::Id;
using kc::max;
using kc::maxOf;
using kc::min;
using kc::minOf;
using kc::Name;
using kc::Nanoseconds;
using kc::Opt;
using kc::Str;
using kc::Tag;
using kc::u16;
using kc::u32;
using kc::u64;
using kc::u8;
using kc::Uuid;
using kc::Wrapper;

template <typename Owner>
class FactoryGuard {
    friend Owner;

    FactoryGuard() = default;

   public:
    // Keep the guard out of std::bit_cast and implicit lifetime creation.
    ~FactoryGuard() {}
};

}  // namespace sl

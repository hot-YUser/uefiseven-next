#include "test_framework.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace {

std::span<const std::uint8_t> as_bytes(std::string_view s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

void test_nist_vectors() {
    CHECK(uefiseven_iso::sha256_hex(as_bytes("")) ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(uefiseven_iso::sha256_hex(as_bytes("abc")) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(uefiseven_iso::sha256_hex(
              as_bytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    // 1,000,000 'a' bytes (NIST long message test)
    std::vector<std::uint8_t> million_a(1'000'000, static_cast<std::uint8_t>('a'));
    CHECK(uefiseven_iso::sha256_hex(million_a) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // Incremental odd-chunk streaming equivalence
    uefiseven_iso::Sha256 ctx;
    std::size_t pos = 0;
    for (std::size_t step : {1U, 7U, 63U, 64U, 65U, 1000U, 998800U}) {
        ctx.update(std::span<const std::uint8_t>(million_a.data() + pos, step));
        pos += step;
    }
    CHECK(pos == million_a.size());
    CHECK(ctx.finalize_hex() ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

} // namespace

int main() {
    test_nist_vectors();
    return uefiseven_test::finish("test_sha256");
}

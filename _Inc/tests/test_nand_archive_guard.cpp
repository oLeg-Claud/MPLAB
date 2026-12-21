// Compile with MSVC /std:c++17 or a C++17 host compiler. No hardware/serial I/O.
#include "../nand_archive_guard.hpp"
#include <cstdint>
#include <cstdio>

static unsigned failures;
static void expect(bool value, const char* label) {
    if (!value) {
        std::fprintf(stderr, "FAIL %s\n", label);
        ++failures;
    }
}

int main() {
    // Query only the shared ECC decode; BUSY and command completion belong
    // to the driver, not this predicate. Exercise every bit combination.
    for (unsigned status=0; status<256; ++status) {
        const unsigned code=(status>>4)&7;
        const bool readable=code==0 || code==1 || code==3 || code==5;
        expect(nand_archive::eccReadable(static_cast<uint8_t>(status))==readable,
               "ECC status classification");
    }

    // A pending (zero-block) trip may be resumed only when the two sources
    // agree it follows the scanned last trip and point to one initial block.
    using nand_archive::pending;
    expect(pending(8,0,10,10,7),"pending next known trip");
    expect(!pending(8,0,9,10,7),"different start/end blocks");
    expect(!pending(8,1,10,10,7),"nonempty persisted trip is not pending");
    expect(!pending(8,0,10,10,8),"on-media trip already allocated");
    expect(!pending(8,0,10,10,6),"gap in trip sequence");
    expect(!pending(8,0,10,10,9),"stale persisted trip");
    expect(pending(0xfffe,0,10,10,0xfffd),"last valid trip number");
    expect(!pending(0xffff,0,10,10,0xfffe),"reserved trip number");
    expect(!pending(0,0,10,10,0xffff),"trip counter must not wrap");

    using nand_archive::alignedTail;
    expect(alignedTail(0,32),"empty valid record boundary");
    expect(alignedTail(6144,48),"page run with whole records");
    expect(alignedTail(0xffffffffu,3),"boundary uses full 32-bit byte offset");
    expect(!alignedTail(2048,110),"torn record at page boundary");
    expect(!alignedTail(2049,32),"one stray byte past record boundary");
    expect(!alignedTail(0,0),"zero record size at first page");
    expect(!alignedTail(2048,0),"zero record size after data");

    if (failures) {
        std::fprintf(stderr, "%u NAND archive guard checks failed\n",failures);
        return 1;
    }
    std::puts("PASS NAND archive guard: 256 ECC statuses, 9 pending states, 7 tail boundaries");
    return 0;
}

#include <assert.h>
#include "proto.h"

int main(void) {
    const size_t header = offsetof(struct ph_pic, data);
    const uint32_t picture_size = PH_CHUNK + 64;
    struct ph_pic chunk = { .off = 0, .n = PH_CHUNK };
    assert(ph_pic_chunk_valid(&chunk, header + PH_CHUNK, picture_size));
    assert(ph_pic_chunk_valid(&chunk, header + PH_CHUNK, PH_CHUNK));
    assert(!ph_pic_chunk_valid(&chunk, header - 1, picture_size));
    assert(!ph_pic_chunk_valid(&chunk, header + PH_CHUNK - 1, picture_size));
    assert(!ph_pic_chunk_valid(&chunk, header + PH_CHUNK, 0));

    chunk.n = PH_CHUNK - 1;
    assert(!ph_pic_chunk_valid(&chunk, header + chunk.n, picture_size));

    chunk.off = PH_CHUNK;
    chunk.n = 64;
    assert(ph_pic_chunk_valid(&chunk, header + chunk.n, picture_size));
    assert(!ph_pic_chunk_valid(&chunk, header + chunk.n - 1, picture_size));
    assert(!ph_pic_chunk_valid(&chunk, header + chunk.n, PH_CHUNK));

    chunk.n = 65;
    assert(!ph_pic_chunk_valid(&chunk, header + chunk.n, picture_size));
    chunk.n = 0;
    assert(!ph_pic_chunk_valid(&chunk, header, picture_size));

    chunk.off = PH_CHUNK - 1;
    chunk.n = 65;
    assert(!ph_pic_chunk_valid(&chunk, header + chunk.n, picture_size));
    return 0;
}

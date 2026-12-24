#include <AJA/AjaPinnedBufferPool.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace
{
// Records what the pool asks of the card, and fails chosen allocations or
// locks. The driver requires an unlock with the exact address and size of a
// lock (ntv2dma.c dmaPageRootRemove rejects size 0 and size != userSize).
struct FakeCard
{
  struct Call
  {
    const void* ptr;
    std::uint32_t bytes;
  };
  std::vector<Call> locks, unlocks;
  int allocations = 0;
  int failAllocation = -1; // 0-based index of the allocation to fail
  int lockCalls = 0;
  int failLock = -1;
};

struct FakeOps
{
  FakeCard* card{};
  AVBufferRef* allocate(std::uint32_t bytes) noexcept
  {
    if(card->allocations++ == card->failAllocation)
      return nullptr;
    return av_buffer_alloc(bytes);
  }
  bool lock(const void* ptr, std::uint32_t bytes) noexcept
  {
    if(card->lockCalls++ == card->failLock)
      return false;
    card->locks.push_back({ptr, bytes});
    return true;
  }
  void unlock(const void* ptr, std::uint32_t bytes) noexcept
  {
    card->unlocks.push_back({ptr, bytes});
  }
};

using Pool = Gfx::AJA::PinnedBufferPool<FakeOps, 8>;

// Every lock is undone exactly once, with its own address and size. An address
// may be locked again after its buffer was freed.
void checkBalanced(const FakeCard& card)
{
  REQUIRE(card.unlocks.size() == card.locks.size());
  for(const auto& l : card.locks)
  {
    const auto same = [&l](const FakeCard::Call& c) {
      return c.ptr == l.ptr && c.bytes == l.bytes;
    };
    CHECK(
        std::count_if(card.unlocks.begin(), card.unlocks.end(), same)
        == std::count_if(card.locks.begin(), card.locks.end(), same));
  }
}
}

TEST_CASE("a pool that fails midway unpins what it pinned, with its size", "[aja]")
{
  FakeCard card;
  card.failAllocation = 3;
  {
    Pool pool{FakeOps{&card}};
    AVFrame* f = av_frame_alloc();
    CHECK(pool.attach(*f, 4096) == nullptr);
    av_frame_free(&f);

    CHECK(card.locks.size() == 3);
    for(const auto& l : card.locks)
      CHECK(l.bytes == 4096);
    checkBalanced(card);
    CHECK(pool.frameSize() == 0);
  }
  // Destroying the empty pool must not unlock again.
  CHECK(card.unlocks.size() == 3);
}

TEST_CASE("a frame size change unpins each buffer with its old size", "[aja]")
{
  FakeCard card;
  Pool pool{FakeOps{&card}};
  REQUIRE(pool.ensure(4096));
  REQUIRE(card.locks.size() == 8);
  REQUIRE(pool.ensure(4096)); // same size: no re-pin
  CHECK(card.locks.size() == 8);

  // The new size fails midway: the old pins are released with 4096, the
  // partial new ones with 8192.
  card.failAllocation = card.allocations + 5;
  CHECK_FALSE(pool.ensure(8192));
  CHECK(card.locks.size() == 13);
  checkBalanced(card);

  card.failAllocation = -1;
  REQUIRE(pool.ensure(8192));
  pool.release();
  checkBalanced(card);
  for(std::size_t i = 13; i < card.locks.size(); ++i)
    CHECK(card.locks[i].bytes == 8192);
}

TEST_CASE("a buffer the card refused to pin is not unpinned", "[aja]")
{
  FakeCard card;
  card.failLock = 2;
  {
    Pool pool{FakeOps{&card}};
    REQUIRE(pool.ensure(4096));
    CHECK(card.locks.size() == 7);
  }
  checkBalanced(card);
}

TEST_CASE("frames hold pool buffers by reference, beyond a release", "[aja]")
{
  FakeCard card;
  Pool pool{FakeOps{&card}};
  std::vector<AVFrame*> frames;
  for(int i = 0; i < Pool::capacity; ++i)
  {
    AVFrame* f = av_frame_alloc();
    REQUIRE(pool.attach(*f, 1024) != nullptr);
    frames.push_back(f);
  }
  // Every buffer is in flight: the caller falls back to its own allocation.
  AVFrame* extra = av_frame_alloc();
  CHECK(pool.attach(*extra, 1024) == nullptr);

  av_frame_unref(frames[0]);
  CHECK(pool.attach(*extra, 1024) != nullptr);

  // A format change while frames are held: the buffers are unpinned but stay
  // valid for the frames that hold them.
  pool.release();
  checkBalanced(card);
  frames[1]->data[0][0] = 42;
  CHECK(frames[1]->data[0][0] == 42);

  av_frame_free(&extra);
  for(auto* f : frames)
    av_frame_free(&f);
}

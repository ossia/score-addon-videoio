#pragma once

extern "C" {
#include <libavutil/buffer.h>
#include <libavutil/frame.h>
}

#include <array>
#include <cstdint>
#include <utility>

namespace Gfx::AJA
{

/**
 * @brief Pool of page-locked DMA buffers, allocated and pinned once per frame
 *        size.
 *
 * Avoids re-doing, every captured frame, a full-frame av_buffer_alloc/free
 * (>128 KB => glibc mmap/munmap churn) and a DMABufferLock (a get_user_pages
 * pin over the whole frame). Buffers are handed to frames by refcount
 * (av_buffer_ref), so av_frame_unref on recycle just drops the ref; the pool
 * keeps the last ref and never reallocs.
 *
 * @p Ops provides:
 *   AVBufferRef* allocate(std::uint32_t bytes);
 *   bool lock(const void* ptr, std::uint32_t bytes);
 *   void unlock(const void* ptr, std::uint32_t bytes);
 *
 * The ntv2 driver finds a pin by virtual address and requires the unlock size
 * to equal the locked size, so each buffer remembers the size it was pinned
 * with, including when the pool was only partly built.
 */
template <typename Ops, int N = 8>
class PinnedBufferPool
{
public:
  static constexpr int capacity = N;

  explicit PinnedBufferPool(Ops ops = {}) noexcept
      : m_ops{std::move(ops)}
  {
  }
  PinnedBufferPool(const PinnedBufferPool&) = delete;
  PinnedBufferPool& operator=(const PinnedBufferPool&) = delete;
  ~PinnedBufferPool() { release(); }

  bool ensure(std::uint32_t frameSize)
  {
    if(m_frameSize == frameSize && m_bufs[0])
      return true;
    release();
    for(int i = 0; i < N; ++i)
    {
      auto*& b = m_bufs[i];
      b = m_ops.allocate(frameSize);
      if(!b)
      {
        release();
        return false;
      }
      if(m_ops.lock(b->data, frameSize))
        m_pinnedBytes[i] = frameSize;
    }
    m_frameSize = frameSize;
    m_next = 0;
    return true;
  }

  // Unpin before dropping the pool's ref: a buffer freed while still pinned,
  // then re-allocated at the same address for the same size, would have the
  // card DMA into the old pages. Only call with no transfer in flight.
  // A frame that still holds a buffer keeps it (now unpinned) alive.
  void release() noexcept
  {
    for(int i = 0; i < N; ++i)
    {
      auto*& b = m_bufs[i];
      if(b && m_pinnedBytes[i] != 0)
        m_ops.unlock(b->data, m_pinnedBytes[i]);
      m_pinnedBytes[i] = 0;
      if(b)
        av_buffer_unref(&b); // drops the pool's ref; sets b = nullptr
    }
    m_frameSize = 0;
  }

  // Attach a free pinned buffer to the frame; null if every buffer is still
  // in flight. A buffer with ref_count == 1 is held only by the pool, so it
  // is safe to DMA into.
  std::uint8_t* attach(AVFrame& f, std::uint32_t frameSize)
  {
    if(!ensure(frameSize))
      return nullptr;
    for(int k = 0; k < N; ++k)
    {
      AVBufferRef* b = m_bufs[(m_next + k) % N];
      if(av_buffer_get_ref_count(b) == 1)
      {
        f.buf[0] = av_buffer_ref(b);
        if(!f.buf[0])
          return nullptr;
        m_next = (m_next + k + 1) % N;
        f.data[0] = b->data;
        return b->data;
      }
    }
    return nullptr;
  }

  std::uint32_t frameSize() const noexcept { return m_frameSize; }

private:
  Ops m_ops;
  std::array<AVBufferRef*, N> m_bufs{};
  std::array<std::uint32_t, N> m_pinnedBytes{};
  std::uint32_t m_frameSize{0};
  int m_next{0};
};

}

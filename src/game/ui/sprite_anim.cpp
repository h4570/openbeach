#include "core/frame_profiler.h"

#include "core/pack_path.h"
#include "game/ui/sprite_anim.h"
#include "game/ui/sprite_bank.h"
#include "game/ui/sprite_deferral.h"
#include "game/ui/sprite_prefetch_pause.h"
#include "game/ui/sprite_warm_slots.h"

#include "game/game/diagnostics.h"
#include "game/game/game_accessors.h"
#include "game/ui/sprite.h"
#include "core/log.h"
#include "core/call_counter.h"

#include <cstdlib>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#ifndef __EMSCRIPTEN__
#include <thread>
#endif
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace obl::ui {
namespace {

using Anim = ui::SpriteAnim;
test::CallCounter g_calls("ui.sprite-anim");

constexpr uint32_t kDirectionalSize = 0x1f400;

// The converted animation an engine animation reads its frames from; SpriteAnim::m_dataOffset holds its index.
struct PackAnim {
    sprite_pack::Anim anim;
    bool metadataOnly = false;
    std::vector<uint32_t> rgba;
    bool directional = false; // the unique frames of each direction are a range of their own, in direction order
    std::array<int, 9> first{}; // first unique frame of each direction; first[directions] = uniqueFrames
    std::array<uint32_t, 8> base{}; // offset of each direction's frames in the animation's (virtual) frame data
};
std::filesystem::path g_spritesDirectory;
std::vector<std::unique_ptr<PackAnim>> g_anims;

// Through FatalError, so the browser's page hears of it (an exit inside its main loop would only end the frame).
[[noreturn]] void Failure(const char* detail)
{
    game::FatalError("sprite animation: %s", detail);
    std::abort(); // FatalError exits the process
}

const PackAnim& Pack(const Anim& a)
{
    if (a.m_dataOffset >= g_anims.size()) Failure("animation without converted frames");
    return *g_anims[a.m_dataOffset];
}

// Destruct and Unload release the typed frame/name arrays.
template<class T> T* Copy(const T* data, size_t count)
{
    auto* result = new T[count];
    if (!result && count) Failure("allocation failed");
    if (count) std::memcpy(result, data, count * sizeof(T));
    return result;
}

std::vector<uint8_t> Encode(const PackAnim& p, int first, int end, uint32_t base, std::vector<uint32_t>& offsets)
{
    std::vector<uint8_t> data;
    if (p.metadataOnly) {
        // Background rebuilds request frames even without a display. One transparent frame serves every unique frame;
        // logical dimensions, hotspots, timing and frame maps still come from the L1 metadata.
        const std::vector<uint8_t> blank(static_cast<size_t>(p.anim.width) * p.anim.height * 2);
        sprite_pack::EncodeFrame(blank, p.anim.width, p.anim.height, p.anim.Mask(), p.anim.runLength, data);
        std::fill(offsets.begin() + first, offsets.begin() + end, base);
        return data;
    }
    OBL_PROFILE_SCOPE("sprite.decode");
    std::string error;
    if (!sprite_pack::EncodeFrames(g_spritesDirectory, p.anim, first, end, base, data, offsets, error)) Failure(error.c_str());
    return data;
}

void LoadAll(Anim* a)
{
    const PackAnim& p = Pack(*a);
    std::vector<uint32_t> offsets(a->m_uniqueFrames);
    const std::vector<uint8_t> data = Encode(p, 0, a->m_uniqueFrames, 0, offsets);
    OBL_PROFILE_SCOPE("sprite.install");
    a->m_frameIndices = Copy(p.anim.frameMap.data(), p.anim.frameMap.size());
    a->m_frameOffsets = Copy(offsets.data(), offsets.size());
    a->m_allLoaded = 1;
    a->m_allData = Copy(data.data(), data.size());
    a->m_loaded = 1;
}

// The offsets of the frames of other directions stay zero until their direction loads: GetFrame reads only those of the
// direction it returns a frame of.
void EnsureDirectionIndex(Anim* a, const PackAnim& p)
{
    if (a->m_directionIndexLoaded) return;
    a->m_frameIndices = Copy(p.anim.frameMap.data(), p.anim.frameMap.size());
    const std::vector<uint32_t> zero(a->m_uniqueFrames);
    a->m_frameOffsets = Copy(zero.data(), zero.size());
    for (int i = 0; i < a->m_directions; ++i) a->m_directionOffsets[i] = p.base[i];
    a->m_directionIndexLoaded = 1;
}

void LoadDirection(Anim* a, int d)
{
    const PackAnim& p = Pack(*a);
    a->m_allLoaded = 0;
    EnsureDirectionIndex(a, p);
    std::vector<uint32_t> offsets(a->m_uniqueFrames);
    const std::vector<uint8_t> data = Encode(p, p.first[d], p.first[d + 1], p.base[d], offsets);
    OBL_PROFILE_SCOPE("sprite.install");
    std::copy(offsets.begin() + p.first[d], offsets.begin() + p.first[d + 1], a->m_frameOffsets + p.first[d]);
    a->m_directionData[d] = Copy(data.data(), data.size());
    a->m_loaded = 1;
}

// ---- background decoding ---------------------------------------------------------------------------------------------------------
// Decoding an animation's sheet takes the handheld's A53 150-375 ms, and GetFrame does it in the frame that first draws it (the
// directions of a guest's animation share one sheet, so each new direction decodes it again). With EnableSpritePrefetch worker
// threads decode whole animations ahead of time. The queue holds first the cold animations of the frame about to draw (the workers
// then decode them alongside the game's thread), then those near the view or ahead of the camera and the other directions of one
// that just loaded; the warm lane holds the rest of the map, decoded while nothing nearer waits. GetFrame takes the prepared
// frames, waits for an animation a worker is decoding, and otherwise loads as before. The frames are byte for byte those of the
// inline load (sprite_pack::SliceFrames).
struct Prepared {
    std::vector<uint8_t> data; // every unique frame, base 0
    std::vector<uint32_t> offsets;
    std::string error;
    std::chrono::steady_clock::time_point done;
    bool warm = false; // speculative: the first to go when the cache is full
};

// A copy of what the decode needs: the game's thread can grow g_anims while a worker decodes.
struct Job {
    uint32_t index; // SpriteAnim::m_dataOffset
    sprite_pack::Anim anim;
    std::filesystem::path directory;
    bool warm = false;
    bool urgent = false; // a draw waits for it
};

struct IdleJob {
    uint32_t index = 0;
    Prepared prepared;
    sprite_pack::FrameEncoder encoder;
    bool urgent = false;
};

struct Prefetch {
#ifndef __EMSCRIPTEN__
    ~Prefetch();
    void RunWorker();

    std::vector<std::thread> workers;
    bool stopping = false; // under mutex
#endif
    SpriteWarmSlots warmSlots; // under mutex; the workers' share of speculative decoding
    std::mutex mutex;
    std::condition_variable wake, decoded;
    std::deque<Job> queue; // the animations of the frame being drawn at the front, the near ones behind
    std::deque<Job> warm;
    std::unordered_set<uint32_t> pending; // queued or being decoded
    std::unordered_set<uint32_t> decoding;
    std::unordered_map<uint32_t, Prepared> results;
    size_t resultBytes = 0;
    std::optional<IdleJob> idleJob; // idle mode only (game thread only)
    std::optional<IdleJob> parked; // idle mode: a job set aside half done for one a draw waits for
};

// Prepared frames that nothing drew yet; beyond the cap the oldest go, speculative ones first. Warm jobs start only while an eighth
// of it is free for the near ones, so a map larger than the cache does not decode the same sheets over and over (the large
// converted parks warm about 50 MB).
constexpr size_t kPreparedBytes = 64u << 20;
constexpr size_t kPreparedBytesIdle = 64u << 20;
// Idle-mode prefetch only spends spare time: a small slice per frame, none once the frame is long or while the camera moves.
constexpr std::chrono::microseconds kPrefetchMaxBudget{800};
constexpr std::chrono::microseconds kPrefetchFrameCeiling{10000};
std::unique_ptr<Prefetch> g_prefetch; // owned by the game's thread
bool g_idleMode; // no worker thread (the browser has none): PumpSpritePrefetch drains the queue on the game's thread
std::optional<std::chrono::steady_clock::time_point> g_frameStart;
SpritePrefetchPause g_prefetchPause;
std::atomic<uint64_t> g_drawnJobs, g_warmJobs; // for SpritePrefetchCounts
std::chrono::microseconds g_urgentBudget; // idle mode: what the next pump may spend on sheets a draw waits for
// Draws waiting for a sheet (game thread only).
SpriteDeferral g_deferral;
bool g_deferralEnabled = true;
bool g_deferralScope;
uint32_t g_drawPass = 1;
SpriteDeferralCounts g_deferralCounts;

// The visible animations still to decode, kept between frames for the capacity.
std::vector<const SpriteAnim*>& Cold()
{
    static std::vector<const SpriteAnim*> cold;
    return cold;
}

size_t PreparedCap()
{
    return g_idleMode ? kPreparedBytesIdle : kPreparedBytes;
}

// Warm jobs start only below this, so an eighth of the cap stays for the near ones.
size_t WarmCap()
{
    return PreparedCap() - PreparedCap() / 8;
}

#ifndef __EMSCRIPTEN__
// A worker decodes the whole sheet in one pass so it can publish every direction together.
Prepared Decode(const Job& job)
{
    Prepared prepared;
    prepared.offsets.resize(job.anim.uniqueFrames);
    {
        profile::WorkerScope decode("sprite.decode");
        sprite_pack::EncodeFrames(job.directory, job.anim, 0, job.anim.uniqueFrames, 0, prepared.data, prepared.offsets, prepared.error);
    }
    prepared.done = std::chrono::steady_clock::now();
    prepared.warm = job.warm;
    return prepared;
}
#endif

// Takes the next job, Visible and Near before Warm; false when none may start. The caller holds pf.mutex.
bool NextJob(Prefetch& pf, Job& job)
{
    std::deque<Job>* lane = nullptr;
    if (!pf.queue.empty())
        lane = &pf.queue;
    else if (!pf.warm.empty() && pf.warmSlots.Free() && pf.resultBytes < WarmCap())
        lane = &pf.warm;
    if (!lane) return false;
    job = std::move(lane->front());
    lane->pop_front();
    pf.decoding.insert(job.index);
    return true;
}

// Files the result of job `index` and drops the oldest prepared frames beyond the cap, speculative ones first. The caller holds
// pf.mutex.
void Store(Prefetch& pf, uint32_t index, Prepared&& prepared)
{
    pf.decoding.erase(index);
    pf.pending.erase(index);
    pf.resultBytes += prepared.data.size();
    pf.results[index] = std::move(prepared);
    while (pf.resultBytes > PreparedCap() && pf.results.size() > 1) {
        auto oldest = pf.results.begin();
        for (auto it = pf.results.begin(); it != pf.results.end(); ++it) {
            const Prepared &candidate = it->second, &current = oldest->second;
            if (candidate.warm != current.warm ? candidate.warm : candidate.done < current.done) oldest = it;
        }
        pf.resultBytes -= oldest->second.data.size();
        pf.results.erase(oldest);
    }
    pf.decoded.notify_all();
}

#ifndef __EMSCRIPTEN__
Prefetch::~Prefetch()
{
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    // Let in-flight decodes finish before destroying the queue or tearing down the host.
    for (auto& worker : workers) worker.join();
    if (!workers.empty()) OBL_LOG("sprite prefetch: joined %zu workers, discarded %zu jobs", workers.size(), pending.size());
}

void Prefetch::RunWorker()
{
    std::unique_lock lock(mutex);
    for (;;) {
        Job job;
        wake.wait(lock, [&] { return stopping || NextJob(*this, job); });
        if (stopping) return;
        if (job.warm) warmSlots.Take();
        lock.unlock();
        Prepared prepared = Decode(job);
        lock.lock();
        if (job.warm) warmSlots.Release(); // this worker takes the next warm job itself, unless nearer ones wait
        if (stopping) return;
        Store(*this, job.index, std::move(prepared));
    }
}
#endif

// Whether every frame of `a` is loaded, together or by direction.
bool Complete(const Anim* a)
{
    if (!a->m_loaded) return false;
    if (a->m_allLoaded) return true;
    for (int d = 0; d < a->m_directions; ++d)
        if (!a->m_directionData[d]) return false;
    return true;
}

// Where a request goes: Drawn jobs to the front of the queue, so the one drawn last starts first and the workers meet the game's
// thread, which draws from the other end, in the middle.
// Urgent jobs, which a draw waits for, go to the front too.
enum class Lane { Urgent, Drawn, Near, Warm };

// Files `job` in `lane`. The caller holds pf.mutex.
void Enqueue(Prefetch& pf, Job&& job, Lane lane)
{
    job.warm = lane == Lane::Warm;
    job.urgent |= lane == Lane::Urgent;
    if (lane == Lane::Warm) {
        pf.warm.push_back(std::move(job));
        g_warmJobs.fetch_add(1, std::memory_order_relaxed);
    } else if (lane == Lane::Drawn || lane == Lane::Urgent) {
        pf.queue.push_front(std::move(job));
    } else {
        pf.queue.push_back(std::move(job));
    }
}

// Takes the queued job of `index` out of `queue`; false when it is not there.
bool Dequeue(std::deque<Job>& queue, uint32_t index, Job& job)
{
    const auto it = std::find_if(queue.begin(), queue.end(), [&](const Job& queued) { return queued.index == index; });
    if (it == queue.end()) return false;
    job = std::move(*it);
    queue.erase(it);
    return true;
}

// Whether `a` has frames left to decode and no worker holds or decodes them. The caller holds pf.mutex.
bool Wanted(const Prefetch& pf, const Anim* a)
{
    if (a->m_dataOffset >= g_anims.size() || g_anims[a->m_dataOffset]->metadataOnly || Complete(a)) return false;
    return !pf.results.count(a->m_dataOffset) && !pf.decoding.count(a->m_dataOffset);
}

// Queues `a` in `lane` unless it is loaded whole, prepared or being decoded; a nearer request moves a queued job up. Returns
// whether a worker may have a new job. The caller holds pf.mutex.
bool Request(Prefetch& pf, const Anim* a, Lane lane)
{
    if (!Wanted(pf, a)) return false;
    const uint32_t index = a->m_dataOffset;
    if (pf.pending.insert(index).second) {
        Enqueue(pf, {index, g_anims[index]->anim, g_spritesDirectory}, lane);
        return true;
    }
    Job job;
    if (lane == Lane::Warm) return false;
    const bool toFront = lane == Lane::Drawn || lane == Lane::Urgent;
    if (!Dequeue(pf.warm, index, job) && !(toFront && Dequeue(pf.queue, index, job))) return false;
    Enqueue(pf, std::move(job), lane);
    return true;
}

// Wakes a worker only for a new job: the map's objects ask every frame, and a futile wake-up makes the worker take the mutex
// from the game's thread (on Linux each one is a futex hand-over).
void Request(const Anim* a, Lane lane)
{
    if (!g_prefetch) return;
    if (a->m_dataOffset < g_anims.size() && Complete(a)) return; // the common case, without the lock
    Prefetch& pf = *g_prefetch;
    bool queued;
    {
        std::lock_guard lock(pf.mutex);
        queued = Request(pf, a, lane);
    }
    if (queued) pf.wake.notify_one();
}

// Whether the room left by frames that went away lets warm jobs start again. The caller holds pf.mutex.
bool WarmMayStart(const Prefetch& pf, size_t before)
{
    return !pf.warm.empty() && before >= WarmCap() && pf.resultBytes < WarmCap();
}

// The half-done idle job of animation `index`, running or set aside; null when there is none. The caller holds pf.mutex.
std::optional<IdleJob>* FindIdle(Prefetch& pf, uint32_t index)
{
    for (auto* slot : {&pf.idleJob, &pf.parked})
        if (*slot && (*slot)->index == index) return slot;
    return nullptr;
}

// The prepared frames of `a`, waiting while a worker decodes them; false when they are not prepared (queued only, or never asked).
bool TakePrepared(const Anim* a, Prepared& out)
{
    if (!g_prefetch) return false;
    Prefetch& pf = *g_prefetch;
    std::unique_lock lock(pf.mutex);
    if (auto* slot = FindIdle(pf, a->m_dataOffset)) {
        IdleJob job = std::move(**slot);
        slot->reset();
        pf.decoding.erase(job.index);
        pf.pending.erase(job.index);
        lock.unlock();
        {
            g_prefetchPause.NoteForegroundDecode();
            OBL_PROFILE_SCOPE("sprite.decode");
            job.encoder.Finish(job.prepared.data, job.prepared.offsets, job.prepared.error);
        }
        job.prepared.done = std::chrono::steady_clock::now();
        out = std::move(job.prepared);
        return true;
    }
    if (pf.decoding.count(a->m_dataOffset)) {
        OBL_PROFILE_SCOPE("sprite.prefetch_wait");
        pf.decoded.wait(lock, [&] { return !pf.decoding.count(a->m_dataOffset); });
    }
    const auto it = pf.results.find(a->m_dataOffset);
    if (it == pf.results.end()) return false;
    out = std::move(it->second);
    const size_t before = pf.resultBytes;
    pf.resultBytes -= out.data.size();
    pf.results.erase(it);
    const bool wake = WarmMayStart(pf, before);
    lock.unlock();
    if (wake) pf.wake.notify_all();
    return true;
}

// Drops what the workers hold for `a` once the game's thread loaded it whole: a queued job would decode the sheet a second time,
// and its frames would then wait for nothing until the cap pushed them out. A job being decoded runs on: its result serves the
// next load of `a` after an unload, or the cap pushes it out.
void Forget(const Anim* a)
{
    if (!g_prefetch) return;
    Prefetch& pf = *g_prefetch;
    std::unique_lock lock(pf.mutex);
    const uint32_t index = a->m_dataOffset;
    if (auto* slot = FindIdle(pf, index)) {
        slot->reset();
        pf.decoding.erase(index);
        pf.pending.erase(index);
    } else if (!pf.decoding.count(index) && pf.pending.erase(index)) {
        Job job;
        if (!Dequeue(pf.queue, index, job)) Dequeue(pf.warm, index, job);
    }
    if (const auto it = pf.results.find(index); it != pf.results.end()) {
        const size_t before = pf.resultBytes;
        pf.resultBytes -= it->second.data.size();
        pf.results.erase(it);
        if (WarmMayStart(pf, before)) {
            lock.unlock();
            pf.wake.notify_all();
        }
    }
}

// Prepared frames into `a`, as LoadAll or LoadDirection load them; directions already loaded stay as they are.
void Install(Anim* a, const PackAnim& p, const Prepared& r)
{
    OBL_PROFILE_SCOPE("sprite.install");
    if (!r.error.empty()) Failure(r.error.c_str());
    if (a->m_dataSize < kDirectionalSize) {
        if (a->m_loaded) return;
        a->m_frameIndices = Copy(p.anim.frameMap.data(), p.anim.frameMap.size());
        a->m_frameOffsets = Copy(r.offsets.data(), r.offsets.size());
        a->m_allLoaded = 1;
        a->m_allData = Copy(r.data.data(), r.data.size());
        a->m_loaded = 1;
        return;
    }
    a->m_allLoaded = 0;
    EnsureDirectionIndex(a, p);
    std::vector<uint32_t> offsets(a->m_uniqueFrames);
    for (int d = 0; d < a->m_directions; ++d) {
        if (a->m_directionData[d]) continue;
        const std::vector<uint8_t> data = sprite_pack::SliceFrames(r.data, r.offsets, p.first[d], p.first[d + 1], p.base[d], offsets);
        std::copy(offsets.begin() + p.first[d], offsets.begin() + p.first[d + 1], a->m_frameOffsets + p.first[d]);
        a->m_directionData[d] = Copy(data.data(), data.size());
    }
    a->m_loaded = 1;
}

uint8_t* GetFrame(Anim* a, int frame, int d)
{
    frame = std::min(frame, static_cast<int>(a->m_frames) - 1);
    d = std::min(d, static_cast<int>(a->m_directions) - 1);
    if (!a->m_loaded || (!a->m_allLoaded && !a->m_directionData[d])) {
        OBL_PROFILE_SCOPE("sprite.load");
        Prepared prepared;
        if (TakePrepared(a, prepared)) Install(a, Pack(*a), prepared);
        if (!a->m_loaded || (!a->m_allLoaded && !a->m_directionData[d])) {
            if (g_idleMode) g_prefetchPause.NoteForegroundDecode();
            if (a->m_dataSize < kDirectionalSize)
                LoadAll(a);
            else
                LoadDirection(a, d);
        }
        g_deferral.Done(a->m_dataOffset);
        // The directions still missing come from one decode in the background; a whole animation needs nothing more.
        if (Complete(a))
            Forget(a);
        else
            Request(a, Lane::Near);
    }
    uint32_t offset = a->m_frameOffsets[a->m_frameIndices[d * a->m_frames + frame]];
    return a->m_allLoaded ? a->m_allData + offset : a->m_directionData[d] + (offset - a->m_directionOffsets[d]);
}

// Constructor writes every field except m_lastUsedTime, which stays as the allocator left it.
void Construct(Anim* a)
{
    a->m_name = nullptr;
    a->m_frames = 0;
    a->m_loaded = 0;
    a->m_directions = 0;
    a->m_width = a->m_height = 0;
    a->m_hotspotX = a->m_hotspotY = 0;
    a->m_dataSize = a->m_dataOffset = 0;
    a->m_allData = nullptr;
    a->m_frameOffsets = nullptr;
    a->m_frameIndices = nullptr;
    a->m_uniqueFrames = 0;
    a->m_allLoaded = 0;
    a->m_directionIndexLoaded = 0;
    for (int d = 0; d < 8; ++d) {
        a->m_directionOffsets[d] = 0;
        a->m_directionData[d] = nullptr;
    }
}

void Destruct(Anim* a)
{
    delete[] a->m_name;
    delete[] a->m_allData;
    delete[] a->m_frameOffsets;
    delete[] a->m_frameIndices;
    for (auto* data : a->m_directionData)
        if (data) delete[] data;
}

// Unlike Destruct this frees unconditionally (delete(nullptr) is a no-op) and clears what it released.
void Unload(Anim* a)
{
    a->m_loaded = 0;
    delete[] a->m_frameIndices;
    delete[] a->m_frameOffsets;
    a->m_directionIndexLoaded = 0;
    a->m_frameIndices = nullptr;
    a->m_frameOffsets = nullptr;
    if (a->m_allLoaded) {
        delete[] a->m_allData;
        a->m_allData = nullptr;
        return;
    }
    for (auto*& data : a->m_directionData) {
        if (data) {
            delete[] data;
            data = nullptr;
        }
    }
}

uint32_t Hash(uint32_t hash, const void* data, size_t count)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < count; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

// The bytes of the run-length frame at `frame` (sprite_pack::EncodeFrame's form).
size_t FrameBytes(const uint8_t* frame, const Anim& a, bool mask)
{
    const uint8_t* p = frame;
    for (int y = 0; y < a.m_height; ++y)
        for (int x = 0; x < a.m_width;) {
            const int run = static_cast<int8_t>(*p++);
            if (run > 0 && !mask) p += run;
            x += run < 0 ? -run : run;
        }
    return static_cast<size_t>(p - frame);
}

// Every `stride`-th animation of the live bank (decoding all 447 MB of sheets takes minutes in Debug) loaded whole and
// direction by direction from the converted sheets: both caches return the same frames, a repeated or out-of-range request
void Drive(int stride)
{
    stride = std::max(stride, 1);
    int index = 0;
    const auto* bank = GetSpriteBank();
    if (!bank) Failure("no sprite bank");
    unsigned anims = 0, frames = 0, directional = 0, assertions = 0;
    uint32_t hash = 2166136261u;
    auto check = [&](bool match) {
        ++assertions;
        if (!match) Failure("driver assertion failed");
    };
    for (int s = 0; s < bank->m_spriteCount; ++s) {
        const ui::Sprite& sprite = *bank->m_sprites[s];
        for (int n = 0; n < sprite.m_animCount; ++n) {
            const Anim& live = *sprite.m_anims[n];
            if (index++ % stride) continue;
            const PackAnim& p = Pack(live);
            Anim whole, parts;
            for (Anim* a : {&whole, &parts}) {
                std::memset(a, 0xa5, sizeof(Anim));
                Construct(a);
                AttachPackAnim(a, p.anim); // the pixel oracle loads L2 even when the live bank is metadata-only
            }
            whole.m_dataSize = 0;
            parts.m_dataSize = kDirectionalSize;
            const bool split = p.directional;
            for (int d = live.m_directions - 1; d >= 0; --d) {
                for (int f = 0; f < live.m_frames; ++f) {
                    const uint8_t* a = (&whole)->GetFrame(f, d);
                    const size_t bytes = FrameBytes(a, whole, p.anim.Mask());
                    check(whole.m_allLoaded && a == whole.m_allData + whole.m_frameOffsets[p.anim.frameMap[d * live.m_frames + f]]);
                    if (split) {
                        const uint8_t* b = (&parts)->GetFrame(f, d);
                        check(!parts.m_allLoaded && parts.m_directionData[d] && std::memcmp(a, b, bytes) == 0);
                    }
                    hash = Hash(hash, a, bytes);
                    ++frames;
                }
            }
            uint8_t* last = (&whole)->GetFrame(live.m_frames - 1, live.m_directions - 1);
            check((&whole)->GetFrame(live.m_frames, live.m_directions) == last);
            check((&whole)->GetFrame(0x7fffffff, 0x7fffffff) == last);
            check(std::memcmp(whole.m_frameIndices, p.anim.frameMap.data(), p.anim.frameMap.size() * 2) == 0);
            for (Anim* a : {&whole, &parts}) {
                Unload(a);
                check(!a->m_loaded && !a->m_directionIndexLoaded && !a->m_frameIndices && !a->m_frameOffsets && !a->m_allData);
                for (auto* data : a->m_directionData) check(!data);
                Destruct(a);
            }
            directional += split ? 1 : 0;
            ++anims;
        }
    }
    OBL_LOG("autotest: sprite-anim-drive anims=%u frames=%u directional=%u assertions=%u hash=%u", anims, frames, directional, assertions,
            hash);
}

} // namespace

void SpriteAnim::LoadAll()
{
    g_calls.Count();
    ::obl::ui::LoadAll(this);
}
void SpriteAnim::LoadDirection(int d)
{
    g_calls.Count();
    ::obl::ui::LoadDirection(this, d);
}
uint8_t* SpriteAnim::GetFrame(int frame, int d)
{
    g_calls.Count();
    return ::obl::ui::GetFrame(this, frame, d);
}

void SpriteAnim::Construct()
{
    g_calls.Count();
    ::obl::ui::Construct(this);
}

void SpriteAnim::Destruct()
{
    g_calls.Count();
    ::obl::ui::Destruct(this);
}

void SpriteAnim::Unload()
{
    g_calls.Count();
    ::obl::ui::Unload(this);
}

void AttachPackAnim(Anim* a, sprite_pack::Anim pack, bool metadataOnly, std::vector<uint32_t> rgba)
{
    if (pack.directions > 8) Failure("more than eight directions");
    a->m_name = Copy(pack.name.c_str(), pack.name.size() + 1);
    a->m_frames = pack.frames;
    a->m_directions = pack.directions;
    a->m_width = pack.width;
    a->m_height = pack.height;
    a->m_hotspotX = pack.hotspotX;
    a->m_hotspotY = pack.hotspotY;
    a->m_uniqueFrames = pack.uniqueFrames;
    auto p = std::make_unique<PackAnim>();
    p->metadataOnly = metadataOnly || !rgba.empty();
    p->rgba = std::move(rgba);
    // Direction d may load alone when its frames are the unique frames [first[d], first[d + 1]). Its data then sits at a
    // fixed base of two bytes per pixel and frame before it, the most a frame can encode to.
    bool ranges = true;
    for (int d = 0; d < pack.directions; ++d) p->first[d] = pack.frameMap[static_cast<size_t>(d) * pack.frames];
    p->first[pack.directions] = pack.uniqueFrames;
    for (int d = 0; d < pack.directions && ranges; ++d) {
        ranges = p->first[d] < p->first[d + 1] && (d > 0 || p->first[0] == 0);
        for (int f = 0; f < pack.frames && ranges; ++f) {
            const int u = pack.frameMap[static_cast<size_t>(d) * pack.frames + f];
            ranges = u >= p->first[d] && u < p->first[d + 1];
        }
    }
    const uint64_t stride = 2ull * pack.width * pack.height;
    p->directional = ranges && stride * pack.uniqueFrames <= 0xffffffffull;
    for (int d = 0; d < pack.directions; ++d) p->base[d] = static_cast<uint32_t>(p->directional ? stride * p->first[d] : 0);
    const uint64_t pixels = static_cast<uint64_t>(pack.width) * pack.height * pack.uniqueFrames;
    a->m_dataSize = p->directional ? static_cast<uint32_t>(std::min<uint64_t>(pixels, 0xffffffffull)) : 0;
    a->m_dataOffset = static_cast<uint32_t>(g_anims.size());
    p->anim = std::move(pack);
    g_anims.push_back(std::move(p));
}

const uint32_t* GetRgbaFrame(const Anim* anim, int frame, int direction)
{
    const auto& pack = Pack(*anim);
    if (pack.rgba.empty()) return nullptr;
    const auto& a = pack.anim;
    const size_t index = static_cast<size_t>(std::clamp(direction, 0, a.directions - 1)) * a.frames + std::clamp(frame, 0, a.frames - 1);
    return pack.rgba.data() + static_cast<size_t>(a.frameMap[index]) * a.width * a.height;
}

void EnableSpritePrefetch(PrefetchMode mode)
{
    if (g_prefetch) return;
#ifdef __EMSCRIPTEN__
    mode = PrefetchMode::Idle;
#endif
    auto prefetch = std::make_unique<Prefetch>();
    g_idleMode = mode == PrefetchMode::Idle;
#ifndef __EMSCRIPTEN__
    if (!g_idleMode) {
        // A camera jump reveals dozens of cold sheets at once, and one sheet decodes on one core.
        constexpr size_t kMaxWorkers = 3; // one core stays with the game's thread
        const unsigned cores = std::thread::hardware_concurrency();
        const size_t workers = std::clamp<size_t>(cores > 1 ? cores - 1 : 1, 1, kMaxWorkers);
        prefetch->workers.reserve(workers);
        for (size_t i = 0; i < workers; ++i) prefetch->workers.emplace_back(&Prefetch::RunWorker, prefetch.get());
    }
#endif
    g_prefetch = std::move(prefetch);
}

void StopSpritePrefetch()
{
    g_prefetch.reset();
    g_idleMode = false;
}

void NoteSpritePrefetchCameraMotion(bool zoomChanged)
{
    if (g_idleMode) g_prefetchPause.NoteCameraMotion(zoomChanged);
}

void MarkSpritePrefetchFrameStart()
{
    if (g_idleMode) g_frameStart = std::chrono::steady_clock::now();
}

std::chrono::microseconds SpritePrefetchFrameBudget()
{
    if (!g_idleMode) return std::chrono::microseconds::zero();
    std::optional<std::chrono::microseconds> elapsed;
    if (g_frameStart) elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - *g_frameStart);
    g_frameStart.reset();
    g_urgentBudget = SpriteUrgentBudget(elapsed.value_or(std::chrono::microseconds::zero()));
    if (g_prefetchPause.AdvanceFrame()) return std::chrono::microseconds::zero();
    if (!elapsed) return kPrefetchMaxBudget;
    if (*elapsed >= kPrefetchFrameCeiling) return std::chrono::microseconds::zero();
    return std::min(kPrefetchFrameCeiling - *elapsed, kPrefetchMaxBudget);
}

namespace {

// Whether a draw waits for a job that has not finished. The caller holds pf.mutex.
bool UrgentWaiting(const Prefetch& pf)
{
    return (!pf.queue.empty() && pf.queue.front().urgent) || (pf.idleJob && pf.idleJob->urgent) || (pf.parked && pf.parked->urgent);
}

// Makes pf.idleJob the next job to step; false when there is none. With `urgentOnly`, only a job a draw waits for will do, and a
// half-done other one is set aside for it. The caller holds pf.mutex.
bool PickIdleJob(Prefetch& pf, bool urgentOnly)
{
    const bool queuedUrgent = !pf.queue.empty() && pf.queue.front().urgent;
    if (urgentOnly) {
        if (pf.idleJob && pf.idleJob->urgent) return true;
        if (pf.parked && pf.parked->urgent) {
            std::swap(pf.idleJob, pf.parked);
            return true;
        }
        if (!queuedUrgent) return false;
        if (pf.idleJob) {
            if (pf.parked) return true; // both slots are taken: finish the running one first
            std::swap(pf.idleJob, pf.parked);
        }
    } else {
        if (pf.idleJob) return true;
        if (pf.parked) {
            std::swap(pf.idleJob, pf.parked);
            return true;
        }
    }
    Job job;
    if (!NextJob(pf, job)) return false;
    Prepared prepared;
    prepared.offsets.resize(job.anim.uniqueFrames);
    prepared.warm = job.warm;
    const int uniqueFrames = job.anim.uniqueFrames;
    pf.idleJob.emplace(IdleJob{job.index, std::move(prepared),
            sprite_pack::FrameEncoder(std::move(job.directory), std::move(job.anim), 0, uniqueFrames, 0), job.urgent});
    return true;
}

} // namespace

void PumpSpritePrefetch(std::chrono::microseconds budget)
{
    if (!g_idleMode) return;
    Prefetch& pf = *g_prefetch;
    const auto urgent = std::exchange(g_urgentBudget, std::chrono::microseconds::zero());
    bool urgentOnly = false;
    if (urgent > std::chrono::microseconds::zero()) {
        std::lock_guard lock(pf.mutex);
        urgentOnly = UrgentWaiting(pf);
    }
    if (urgentOnly) budget = std::max(budget, urgent);
    if (budget <= std::chrono::microseconds::zero()) return;
    OBL_PROFILE_SCOPE("sprite.prefetch_pump");
    const auto deadline = std::chrono::steady_clock::now() + budget;
    while (std::chrono::steady_clock::now() < deadline) {
        {
            std::lock_guard lock(pf.mutex);
            if (!PickIdleJob(pf, urgentOnly)) return;
        }
        sprite_pack::EncodeStep step;
        {
            profile::WorkerScope decode("sprite.decode");
            step = pf.idleJob->encoder.Step(deadline, pf.idleJob->prepared.data, pf.idleJob->prepared.offsets, pf.idleJob->prepared.error);
        }
        if (step == sprite_pack::EncodeStep::More) return;
        pf.idleJob->prepared.done = std::chrono::steady_clock::now();
        {
            std::lock_guard lock(pf.mutex);
            Store(pf, pf.idleJob->index, std::move(pf.idleJob->prepared));
        }
        pf.idleJob.reset();
    }
}

void NextSpriteDrawPass()
{
    ++g_drawPass;
}

uint32_t SpriteDrawPass()
{
    return g_drawPass;
}

SpriteDeferralCounts GetSpriteDeferralCounts()
{
    return g_deferralCounts;
}

void NoteSpriteDrawHeld()
{
    ++g_deferralCounts.held;
}

void NoteSpriteDrawSwitched()
{
    ++g_deferralCounts.switched;
}

SpriteDeferralScope::SpriteDeferralScope()
{
    g_deferralScope = true;
}

SpriteDeferralScope::~SpriteDeferralScope()
{
    g_deferralScope = false;
}

bool SpriteDeferralScope::Active()
{
    return g_deferralScope;
}

void CoolSpriteAnim(SpriteAnim* anim)
{
    ::obl::ui::Unload(anim);
    Forget(anim);
    g_deferral.Done(anim->m_dataOffset);
}

void SetSpriteDeferralEnabled(bool enabled)
{
    g_deferralEnabled = enabled;
}

bool DeferSpriteDraw(const SpriteAnim* anim, int direction)
{
    if (!g_prefetch || !g_deferralEnabled || SpriteFrameLoaded(anim, direction)) return false;
    if (anim->m_dataOffset >= g_anims.size() || g_anims[anim->m_dataOffset]->metadataOnly) return false;
    Prefetch& pf = *g_prefetch;
    const uint32_t index = anim->m_dataOffset;
    {
        std::lock_guard lock(pf.mutex);
        if (pf.results.count(index)) return false; // prepared: installing it is cheap
        if (!g_deferral.Wait(index, std::chrono::steady_clock::now())) return false;
        if (auto* slot = FindIdle(pf, index))
            (*slot)->urgent = true;
        else
            Request(pf, anim, Lane::Urgent);
    }
    pf.wake.notify_one();
    return true;
}

bool SpriteFrameLoaded(const SpriteAnim* anim, int direction)
{
    direction = std::min(direction, static_cast<int>(anim->m_directions) - 1);
    return anim->m_loaded && (anim->m_allLoaded || anim->m_directionData[direction]);
}

bool SpritePrefetchEnabled()
{
    return g_prefetch != nullptr;
}

bool SpritePrefetchNearDone()
{
    if (!g_prefetch) return false;
    Prefetch& pf = *g_prefetch;
    std::lock_guard lock(pf.mutex);
    return pf.queue.empty();
}

SpritePrefetchCounts GetSpritePrefetchCounts()
{
    return {g_drawnJobs.load(std::memory_order_relaxed), g_warmJobs.load(std::memory_order_relaxed)};
}

void PrefetchSpriteAnim(const ui::SpriteAnim* anim, PrefetchPriority priority)
{
    Request(anim, priority == PrefetchPriority::Warm ? Lane::Warm : Lane::Near);
}

void PrefetchVisibleSpriteAnims(std::span<const ui::SpriteAnim* const> anims)
{
    if (!g_prefetch) return;
    std::vector<const Anim*>& cold = Cold();
    cold.clear();
    for (const Anim* a : anims)
        // Many guests share an animation; the draw order stays.
        if (a->m_dataOffset < g_anims.size() && !Complete(a) && std::find(cold.begin(), cold.end(), a) == cold.end()) cold.push_back(a);
    if (cold.empty()) return;
    Prefetch& pf = *g_prefetch;
    size_t queued = 0;
    bool wake = false;
    {
        std::lock_guard lock(pf.mutex);
        if (g_idleMode) {
            // Without workers, the planes this frame does not draw still decode after it.
            for (const Anim* a : cold) wake |= Request(pf, a, Lane::Near);
        } else {
            // The largest sheet stays with the game's thread, which decodes it sooner than a worker (a worker decodes every
            // direction) and would only wait for it; the others go to the workers. One cold animation alone stays inline.
            const Anim* largest = nullptr;
            uint64_t largestPixels = 0;
            for (const Anim* a : cold) {
                if (!Wanted(pf, a)) continue;
                const sprite_pack::Anim& anim = g_anims[a->m_dataOffset]->anim;
                const uint64_t pixels = static_cast<uint64_t>(anim.width) * anim.height * anim.uniqueFrames;
                if (!largest || pixels > largestPixels) {
                    largest = a;
                    largestPixels = pixels;
                }
                ++queued;
            }
            if (queued < 2) return;
            --queued;
            for (const Anim* a : cold)
                if (a != largest) wake |= Request(pf, a, Lane::Drawn);
        }
    }
    g_drawnJobs.fetch_add(queued, std::memory_order_relaxed);
    if (wake) pf.wake.notify_all();
}

bool ConfigureSpriteAnimations(const std::filesystem::path& gameDirectory)
{
    g_spritesDirectory = gameDirectory / pack_path::Selected() / "sprites";
    g_calls.SetDriver(&Drive);
    return true;
}

} // namespace obl::ui

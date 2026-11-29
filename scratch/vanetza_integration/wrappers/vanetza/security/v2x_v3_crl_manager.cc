#include "v2x_v3_crl_manager.h"

#include "v2x_v3_crl_loader.h"

#include <vanetza/common/runtime.hpp>
#include <vanetza/security/v3/basic_elements.hpp>

#include <ns3/event-id.h>
#include <ns3/nstime.h>
#include <ns3/simulator.h>

#include <chrono>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace ns3
{
namespace
{

constexpr auto kMinimumRefreshDelay =
    vanetza::Clock::duration{std::chrono::seconds(1)};

} // namespace

struct V2xV3CrlManager::State :
    public std::enable_shared_from_this<V2xV3CrlManager::State>
{
    State(
        const std::filesystem::path& crl_directory,
        const std::string& crl_owner,
        const vanetza::security::HashedId8& root,
        vanetza::security::VerifyService& crl_verifier,
        const vanetza::Runtime& vanetza_runtime,
        bool scheduling_enabled) :
        directory(crl_directory),
        owner(crl_owner),
        expectedRoot(root),
        verifier(crl_verifier),
        runtime(vanetza_runtime),
        schedulingEnabled(scheduling_enabled)
    {
    }

    ~State()
    {
        if (m_refreshEvent.IsPending())
        {
            ns3::Simulator::Cancel(m_refreshEvent);
        }
    }

    bool EnsureValidLocked(
        vanetza::Clock::time_point now,
        std::string& error)
    {
        if (m_snapshot &&
            vanetza::security::v3::convert_time32(now) < m_snapshot->nextUpdate)
        {
            error.clear();
            return true;
        }
        return RefreshLocked(now, error);
    }

    bool RefreshLocked(
        vanetza::Clock::time_point now,
        std::string& error)
    {
        try
        {
            auto replacement = V2xV3CrlLoader::LoadSnapshot(
                directory, owner, expectedRoot, verifier, now);
            m_snapshot = std::make_shared<const V2xV3CrlSnapshot>(
                std::move(replacement));
            error.clear();
            ScheduleRefreshLocked(now, m_snapshot->nextUpdate);
            return true;
        }
        catch (const std::exception& failure)
        {
            error = failure.what();
            ScheduleRetryLocked();
            return false;
        }
    }

    void OnScheduledRefresh()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_refreshEvent = ns3::EventId{};
        std::string error;
        RefreshLocked(runtime.now(), error);
    }

    void ScheduleRefreshLocked(
        vanetza::Clock::time_point now,
        vanetza::security::v3::Time32 next_update)
    {
        if (!schedulingEnabled)
        {
            return;
        }

        const auto deadline =
            vanetza::security::v3::convert_time_point(next_update);
        const auto delay = deadline > now ? deadline - now : kMinimumRefreshDelay;
        const auto half = delay / 2;
        ScheduleDelayLocked(half < kMinimumRefreshDelay ? kMinimumRefreshDelay : half);
    }

    void ScheduleRetryLocked()
    {
        if (schedulingEnabled)
        {
            ScheduleDelayLocked(kMinimumRefreshDelay);
        }
    }

    void ScheduleDelayLocked(vanetza::Clock::duration delay)
    {
        if (m_refreshEvent.IsPending())
        {
            ns3::Simulator::Cancel(m_refreshEvent);
        }
        m_refreshEvent = ns3::EventId{};

        std::weak_ptr<State> weak = shared_from_this();
        m_refreshEvent = ns3::Simulator::Schedule(
            ns3::Seconds(std::chrono::duration<double>(delay).count()),
            [weak]()
            {
                if (auto state = weak.lock())
                {
                    state->OnScheduledRefresh();
                }
            });
    }

    const std::filesystem::path directory;
    const std::string owner;
    const vanetza::security::HashedId8 expectedRoot;
    vanetza::security::VerifyService& verifier;
    const vanetza::Runtime& runtime;
    const bool schedulingEnabled;

    mutable std::mutex m_mutex;
    std::shared_ptr<const V2xV3CrlSnapshot> m_snapshot;
    ns3::EventId m_refreshEvent;
};

V2xV3CrlManager::V2xV3CrlManager(
    const std::filesystem::path& directory,
    const std::string& owner,
    const vanetza::security::HashedId8& expectedRoot,
    vanetza::security::VerifyService& verifier,
    const vanetza::Runtime& runtime,
    bool enableScheduling) :
    m_state(std::make_shared<State>(
        directory, owner, expectedRoot, verifier, runtime, enableScheduling))
{
}

V2xV3CrlManager::~V2xV3CrlManager() = default;

bool
V2xV3CrlManager::EnsureValid(
    vanetza::Clock::time_point now,
    std::string& error)
{
    std::lock_guard<std::mutex> lock(m_state->m_mutex);
    return m_state->EnsureValidLocked(now, error);
}

bool
V2xV3CrlManager::Refresh(
    vanetza::Clock::time_point now,
    std::string& error)
{
    std::lock_guard<std::mutex> lock(m_state->m_mutex);
    return m_state->RefreshLocked(now, error);
}

bool
V2xV3CrlManager::is_revoked(
    const vanetza::security::HashedId8& issuer,
    const vanetza::security::HashedId8& certificate) const
{
    std::lock_guard<std::mutex> lock(m_state->m_mutex);
    if (!m_state->m_snapshot || !m_state->m_snapshot->lookup)
    {
        return true;
    }
    return m_state->m_snapshot->lookup->is_revoked(issuer, certificate);
}

} // namespace ns3

#pragma once

#include <Foundation/Threading/JobSystem.h>
#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/JobSystemWithBarrier.h>

class plJoltJobSystem final : public JPH::JobSystemWithBarrier
{
public:
  plJoltJobSystem(plUInt32 uiMaxJobs, plUInt32 uiMaxBarriers);

  /// Waits for all queued jobs; each releases its Jolt job before it counts as finished.
  ~plJoltJobSystem();

  virtual int GetMaxConcurrency() const override;
  virtual JPH::JobHandle CreateJob(const char* szName, JPH::ColorArg color, const JobFunction& jobFunction, plUInt32 uiNumDependencies = 0) override;

  virtual void QueueJob(Job* pJob) override;
  virtual void QueueJobs(Job** pJobs, plUInt32 uiNumJobs) override;
  virtual void FreeJob(Job* pJob) override;

private:
  /// Wraps a Jolt job in an engine job that runs and releases it. The caller has counted it in pCounter.
  static Plasma::Job* MakeEngineJob(Job* pJob, Plasma::JobCounter* pCounter);

  class CustomJob : public JPH::JobSystem::Job
  {
  public:
    CustomJob(const char* szJobName, JPH::ColorArg color, JPH::JobSystem* pJobSystem, const JobFunction& jobFunction, plUInt32 uiNumDependencies)
      : Job(
          szJobName, color, pJobSystem, [this]()
          { Run(); },
          uiNumDependencies)
      , m_szName(szJobName)
      , m_Function(jobFunction)
    {
    }

    plUInt32 m_uiJobIndex = plInvalidIndex;

  private:
    /// Runs the job's function in a profiling scope with the job's name.
    void Run();

    const char* m_szName; ///< Jolt passes string literals.
    JobFunction m_Function;
  };

  using AvailableJobs = JPH::FixedSizeFreeList<CustomJob>;
  AvailableJobs m_Jobs;

  /// Jobs in flight, plus one held until destruction so Add() is never called on a finished counter.
  Plasma::JobCounter m_Outstanding{1};
};

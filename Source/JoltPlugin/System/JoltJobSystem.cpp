#include <JoltPlugin/JoltPluginPCH.h>

#include <Foundation/Threading/ThreadUtils.h>
#include <JoltPlugin/System/JoltJobSystem.h>

plJoltJobSystem::plJoltJobSystem(plUInt32 uiMaxJobs, plUInt32 uiMaxBarriers)
{
  JobSystemWithBarrier::Init(uiMaxBarriers);

  m_Jobs.Init(uiMaxJobs, uiMaxJobs);
}

plJoltJobSystem::~plJoltJobSystem()
{
  m_Outstanding.Decrement(1);
  Plasma::JobSystem::WaitForCounter(&m_Outstanding, 0, Plasma::JobLane::Worker);
}

int plJoltJobSystem::GetMaxConcurrency() const
{
  return static_cast<int>(plMath::Max(1u, Plasma::JobSystem::GetWorkerCount(Plasma::JobLane::Worker)));
}

JPH::JobHandle plJoltJobSystem::CreateJob(const char* szName, JPH::ColorArg color, const JobFunction& jobFunction, plUInt32 uiNumDependencies)
{
  // Loop until we can get a job from the free list
  plUInt32 index;
  for (;;)
  {
    index = m_Jobs.ConstructObject(szName, color, this, jobFunction, uiNumDependencies);
    if (index != AvailableJobs::cInvalidObjectIndex)
      break;

    PL_ASSERT_DEBUG(false, "No Jolt jobs available!");
    plThreadUtils::YieldTimeSlice();
  }

  CustomJob* job = &m_Jobs.Get(index);
  job->m_uiJobIndex = index;

  // Construct handle to keep a reference, the job is queued below and may immediately complete
  JobHandle handle(job);

  // If there are no dependencies, queue the job now
  if (uiNumDependencies == 0)
    QueueJob(job);

  // Return the handle
  return handle;
}

void plJoltJobSystem::FreeJob(Job* pJob)
{
  m_Jobs.DestructObject(static_cast<CustomJob*>(pJob));
}

void plJoltJobSystem::QueueJob(Job* pJob)
{
  auto* pMyJob = static_cast<CustomJob*>(pJob);
  pMyJob->AddRef();

  m_Outstanding.Add(1);
  Plasma::JobSystem::DispatchLambda(
    [pMyJob]()
    {
      pMyJob->Execute();
      pMyJob->Release();
    },
    &m_Outstanding, Plasma::JobLane::Worker, Plasma::JobFlags::Leaf);
}

void plJoltJobSystem::QueueJobs(Job** pJob, plUInt32 uiNum_Jobs)
{
  for (plUInt32 i = 0; i < uiNum_Jobs; ++i)
  {
    QueueJob(pJob[i]);
  }
}

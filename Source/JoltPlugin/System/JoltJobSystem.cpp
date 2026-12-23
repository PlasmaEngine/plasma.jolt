#include <JoltPlugin/JoltPluginPCH.h>

#include <Foundation/Profiling/Profiling.h>
#include <Foundation/Threading/ThreadUtils.h>
#include <JoltPlugin/System/JoltJobSystem.h>

void plJoltJobSystem::CustomJob::Run()
{
  PL_PROFILE_SCOPE(m_szName);
  m_Function();
}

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

Plasma::Job* plJoltJobSystem::MakeEngineJob(Job* pJob, Plasma::JobCounter* pCounter)
{
  pJob->AddRef();

  Plasma::Job* pEngineJob = Plasma::JobSystem::AllocateJob();
  new (pEngineJob->payload) Job*(pJob);
  pEngineJob->fn = [](Plasma::Job& job, plUInt32)
  {
    Job* pMyJob = job.PayloadAs<Job*>();
    pMyJob->Execute();
    pMyJob->Release();
  };
  pEngineJob->counter = pCounter;
  pEngineJob->lane = static_cast<plUInt16>(Plasma::JobLane::Worker);
  pEngineJob->flags = Plasma::JobFlags::Leaf;
  return pEngineJob;
}

void plJoltJobSystem::QueueJob(Job* pJob)
{
  m_Outstanding.Add(1);
  Plasma::JobSystem::Submit(MakeEngineJob(pJob, &m_Outstanding));
}

void plJoltJobSystem::QueueJobs(Job** pJob, plUInt32 uiNum_Jobs)
{
  if (uiNum_Jobs == 0)
    return;

  // One batch: the engine wakes workers once after the first 16 jobs and once for the rest, instead of once per job.
  plHybridArray<Plasma::Job*, 64> engineJobs;
  engineJobs.SetCountUninitialized(uiNum_Jobs);

  m_Outstanding.Add(static_cast<plInt32>(uiNum_Jobs));
  for (plUInt32 i = 0; i < uiNum_Jobs; ++i)
  {
    engineJobs[i] = MakeEngineJob(pJob[i], &m_Outstanding);
  }

  Plasma::JobSystem::SubmitBatch(engineJobs.GetData(), uiNum_Jobs);
}

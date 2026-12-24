#include "video_worker.h"

#ifdef ARM_ALLOW_MULTI_CORE

#include <circle/synchronize.h>
#include <circle/util.h>

static u16 s_StageBuf[2][VIDEO_STAGE_MAX_W * VIDEO_STAGE_MAX_H] __attribute__((aligned(64)));
static u16 s_WorkerRowBuf[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static u16 s_WorkerHRow0[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static u16 s_WorkerHRow1[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static TBlitCache s_WorkerBlitCache;

CSpinLock CVideoWorker::s_MailboxLock (TASK_LEVEL);

void CVideoWorker::LockMailbox(void)
{
    s_MailboxLock.Acquire();
}

void CVideoWorker::UnlockMailbox(void)
{
    s_MailboxLock.Release();
}

CVideoWorker::CVideoWorker(CMemorySystem *pMemorySystem, CTimer *pTimer)
:
    CMultiCoreSupport(pMemorySystem),
    m_pTimer(pTimer),
    m_bStarted(FALSE),
    m_bCore1Ready(FALSE),
    m_nSubmitSeq(0),
    m_nDoneSeq(0),
    m_nLastBlitUs(0)
{
    memset(m_Jobs, 0, sizeof(m_Jobs));
    memset(&s_WorkerBlitCache, 0, sizeof(s_WorkerBlitCache));
}

CVideoWorker::~CVideoWorker(void)
{
}

boolean CVideoWorker::Start(void)
{
    if (m_bStarted)
        return TRUE;

    if (!Initialize())
        return FALSE;

    m_bStarted = TRUE;

    unsigned nWaited = 0;
    while (!m_bCore1Ready && nWaited < 500)
    {
        if (m_pTimer != 0)
            m_pTimer->MsDelay(1);
        nWaited++;
    }

    return m_bCore1Ready;
}

boolean CVideoWorker::IsRunning(void) const
{
    return m_bStarted && m_bCore1Ready;
}

u16 *CVideoWorker::BeginFrameBuffer(void)
{
    // Wait only if both ping-pong buffers are still queued on Core 1.
    while ((unsigned) (m_nSubmitSeq - m_nDoneSeq) >= 2u)
    {
        WaitForEvent();
    }

    unsigned nSlot = m_nSubmitSeq & 1u;
    return s_StageBuf[nSlot];
}

void CVideoWorker::SubmitFrame(const TVideoJob &Job)
{
    unsigned nSlot = m_nSubmitSeq & 1u;
    m_Jobs[nSlot] = Job;

    DataMemBarrier();
    m_nSubmitSeq++;
    DataMemBarrier();
    SendEvent();
}

void CVideoWorker::Flush(void)
{
    if (!m_bStarted || !m_bCore1Ready)
        return;

    while (m_nDoneSeq != m_nSubmitSeq)
    {
        WaitForEvent();
    }
}

unsigned CVideoWorker::GetLastBlitUs(void) const
{
    return m_nLastBlitUs;
}

void CVideoWorker::DrawExitBar(
    u8 *pPageBase,
    unsigned nPitchBytes,
    unsigned nDstW,
    unsigned nStartHoldMs)
{
    unsigned nBarW = (nDstW >= 400) ? 300u : (nDstW / 2u);
    unsigned nBarH = 12u;
    unsigned nBarX = (nDstW - nBarW) / 2u;
    unsigned nBarY = 6u;
    unsigned nFillW = (nStartHoldMs >= 3000u) ? nBarW : ((nStartHoldMs * nBarW) / 3000u);

    // MAME logo blue (#00ADEF -> RGB565: 0x057D)
    const u16 ColBorder = 0x057Du;
    const u16 ColBg = 0x0086u;
    const u16 ColFill = 0x057Du;

    for (unsigned y = 0; y < nBarH; y++)
    {
        u16 *pRow = (u16 *) (pPageBase + (nBarY + y) * nPitchBytes) + nBarX;
        for (unsigned x = 0; x < nBarW; x++)
        {
            boolean bEdge = (y == 0 || y == nBarH - 1 || x == 0 || x == nBarW - 1);
            if (bEdge)
                pRow[x] = ColBorder;
            else
                pRow[x] = (x < nFillW) ? ColFill : ColBg;
        }
    }
}

void CVideoWorker::Run(unsigned nCore)
{
    if (nCore != 1)
    {
        // Park Cores 2 & 3 cleanly with zero bus contention.
        for (;;)
        {
            WaitForInterrupt();
        }
    }

    m_bCore1Ready = TRUE;
    DataMemBarrier();
    SendEvent();

    for (;;)
    {
        unsigned nDone = m_nDoneSeq;
        if (nDone == m_nSubmitSeq)
        {
            WaitForEvent();
            continue;
        }

        DataMemBarrier();
        unsigned nSlot = nDone & 1u;
        const TVideoJob Job = m_Jobs[nSlot];
        const u16 *pSrc = s_StageBuf[nSlot];

        unsigned nStartUs = (m_pTimer != 0) ? m_pTimer->GetClockTicks() : 0;

        if (Job.pFB != 0 && Job.pFBBase != 0 && Job.nDstPitch != 0
            && Job.nSrcW > 0 && Job.nSrcH > 0)
        {
            if (Job.bClearBothPages)
            {
                memset(Job.pFBBase, 0, Job.nDstPitch * Job.nDstH * 2u);
                s_WorkerBlitCache.nSrcW = 0;
            }
            else if (Job.bClearTopStrip)
            {
                memset(Job.pFBBase, 0, Job.nDstPitch * 22u);
                memset(Job.pFBBase + Job.nDstH * Job.nDstPitch, 0, Job.nDstPitch * 22u);
            }

            BlitCachePrepare(
                &s_WorkerBlitCache,
                Job.nSrcW,
                Job.nSrcH,
                Job.nDstW,
                Job.nDstH,
                4,
                3,
                Job.nFilter);

            u8 *pPageBase = Job.pFBBase + (Job.bFBPage ? (Job.nDstH * Job.nDstPitch) : 0u);

            BlitRGB565Fast(
                pPageBase,
                Job.nDstPitch,
                &s_WorkerBlitCache,
                s_WorkerRowBuf,
                s_WorkerHRow0,
                s_WorkerHRow1,
                pSrc,
                Job.nSrcW,
                Job.bSwapRB);

            if (Job.bDrawExitBar)
            {
                DrawExitBar(pPageBase, Job.nDstPitch, Job.nDstW, Job.nStartHoldMs);
            }

            LockMailbox();
            Job.pFB->SetVirtualOffset(0, Job.bFBPage ? Job.nDstH : 0u);
            UnlockMailbox();
        }

        if (m_pTimer != 0)
            m_nLastBlitUs = m_pTimer->GetClockTicks() - nStartUs;

        DataMemBarrier();
        m_nDoneSeq = nDone + 1u;
        DataMemBarrier();
        SendEvent();
    }
}

#endif // ARM_ALLOW_MULTI_CORE

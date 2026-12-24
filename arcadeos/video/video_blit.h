#ifndef _arcadeos_video_blit_h
#define _arcadeos_video_blit_h

#include <circle/types.h>
#include <circle/util.h>

#define BLIT_MAX_DST_W 1920u

// Cached horizontal lookup table and row buffer to eliminate ALL per-pixel
// divisions and enable fast burst memcpy() into VideoCore framebuffer memory.
struct TBlitCache
{
    unsigned nSrcW;
    unsigned nSrcH;
    unsigned nDstW;
    unsigned nDstH;
    unsigned nAspectNum;
    unsigned nAspectDen;
    unsigned nScaledW;
    unsigned nScaledH;
    unsigned nOffsetX;
    unsigned nOffsetY;
    u16 SrcX[BLIT_MAX_DST_W];
};

static inline void BlitCachePrepare(
    TBlitCache *pCache,
    unsigned nSrcW,
    unsigned nSrcH,
    unsigned nDstW,
    unsigned nDstH,
    unsigned nAspectNum,
    unsigned nAspectDen)
{
    if (pCache == 0 || nSrcW == 0 || nSrcH == 0 || nDstW == 0 || nDstH == 0)
        return;

    if (nAspectNum == 0 || nAspectDen == 0)
    {
        nAspectNum = 4;
        nAspectDen = 3;
    }

    if (pCache->nSrcW == nSrcW
        && pCache->nSrcH == nSrcH
        && pCache->nDstW == nDstW
        && pCache->nDstH == nDstH
        && pCache->nAspectNum == nAspectNum
        && pCache->nAspectDen == nAspectDen)
    {
        return;
    }

    // Fit target display aspect ratio (e.g. 4:3) inside destination bounds.
    unsigned nScaledW = nDstW;
    unsigned nScaledH = (nDstW * nAspectDen) / nAspectNum;
    if (nScaledH > nDstH)
    {
        nScaledH = nDstH;
        nScaledW = (nDstH * nAspectNum) / nAspectDen;
    }
    if (nScaledW > BLIT_MAX_DST_W)
        nScaledW = BLIT_MAX_DST_W;
    if (nScaledW == 0) nScaledW = 1;
    if (nScaledH == 0) nScaledH = 1;

    pCache->nSrcW = nSrcW;
    pCache->nSrcH = nSrcH;
    pCache->nDstW = nDstW;
    pCache->nDstH = nDstH;
    pCache->nAspectNum = nAspectNum;
    pCache->nAspectDen = nAspectDen;
    pCache->nScaledW = nScaledW;
    pCache->nScaledH = nScaledH;
    pCache->nOffsetX = (nDstW - nScaledW) / 2;
    pCache->nOffsetY = (nDstH - nScaledH) / 2;

    // 16.16 fixed-point horizontal map computed ONCE per geometry change.
    u32 nStep = (nSrcW << 16) / nScaledW;
    u32 nAcc = 0;
    for (unsigned x = 0; x < nScaledW; x++)
    {
        unsigned sx = nAcc >> 16;
        if (sx >= nSrcW) sx = nSrcW - 1;
        pCache->SrcX[x] = (u16) sx;
        nAcc += nStep;
    }
}

// Fast RGB565 blit using precomputed horizontal LUT + L1 row buffer +
// vertical row-reuse memcpy() straight into destination stride (bytes).
static inline void BlitRGB565Fast(
    u8 *pDstBase,
    unsigned nDstPitchBytes,
    TBlitCache *pCache,
    u16 *pRowBuf,
    const u16 *pSrc,
    unsigned nSrcPitchPixels,
    boolean bSwapRB)
{
    if (pDstBase == 0 || pCache == 0 || pRowBuf == 0 || pSrc == 0)
        return;

    unsigned nSrcH = pCache->nSrcH;
    unsigned nScaledW = pCache->nScaledW;
    unsigned nScaledH = pCache->nScaledH;
    unsigned nOffsetXBytes = pCache->nOffsetX * sizeof(u16);
    unsigned nRowBytes = nScaledW * sizeof(u16);
    const u16 *pSrcX = pCache->SrcX;

    u32 nYStep = (nSrcH << 16) / nScaledH;
    u32 nYAcc = 0;
    unsigned nPrevSrcY = 0xFFFFFFFFu;

    u8 *pDstRow = pDstBase + pCache->nOffsetY * nDstPitchBytes + nOffsetXBytes;

    for (unsigned y = 0; y < nScaledH; y++)
    {
        unsigned nSrcY = nYAcc >> 16;
        if (nSrcY >= nSrcH) nSrcY = nSrcH - 1;
        nYAcc += nYStep;

        if (nSrcY != nPrevSrcY)
        {
            const u16 *pSrcRow = pSrc + nSrcY * nSrcPitchPixels;
            if (!bSwapRB)
            {
                u32 *pRow32 = (u32 *) pRowBuf;
                unsigned x = 0;
                for (; x + 1 < nScaledW; x += 2)
                {
                    u32 p0 = pSrcRow[pSrcX[x]];
                    u32 p1 = pSrcRow[pSrcX[x + 1]];
                    pRow32[x >> 1] = p0 | (p1 << 16);
                }
                if (x < nScaledW)
                    pRowBuf[x] = pSrcRow[pSrcX[x]];
            }
            else
            {
                for (unsigned x = 0; x < nScaledW; x++)
                {
                    u16 p = pSrcRow[pSrcX[x]];
                    pRowBuf[x] = (u16) (((p & 0x001Fu) << 11) | (p & 0x07E0u) | ((p & 0xF800u) >> 11));
                }
            }
            nPrevSrcY = nSrcY;
        }

        memcpy(pDstRow, pRowBuf, nRowBytes);
        pDstRow += nDstPitchBytes;
    }
}

#endif

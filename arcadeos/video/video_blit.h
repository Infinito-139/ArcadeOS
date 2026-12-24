#ifndef _arcadeos_video_blit_h
#define _arcadeos_video_blit_h

#include <circle/types.h>
#include <circle/util.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#define BLIT_MAX_DST_W 1920u
#define BLIT_MAX_SRC_H 480u

enum TVideoFilter
{
    VideoFilterNearest = 0,
    VideoFilterBilinear,
    VideoFilterSharpBilinear,
    VideoFilterCount
};

// Cached horizontal lookup tables (nearest + bilinear/sharp-bilinear weights)
// eliminating ALL per-pixel divisions inside the blit loop.
struct TBlitCache
{
    unsigned nSrcW;
    unsigned nSrcH;
    unsigned nDstW;
    unsigned nDstH;
    unsigned nAspectNum;
    unsigned nAspectDen;
    unsigned nFilter;
    unsigned nScaledW;
    unsigned nScaledH;
    unsigned nOffsetX;
    unsigned nOffsetY;

    u16 SrcX[BLIT_MAX_DST_W];     // Nearest source X (also X0 for bilinear)
    u16 SrcX1[BLIT_MAX_DST_W];    // Clamped X0 + 1 for bilinear
    u8  FracX[BLIT_MAX_DST_W];    // Blend weight [0..32] baked with sharp curve
};

// Shapes a linear [0..32] fractional coordinate into a crisp sharp-bilinear
// transition: keeps the pixel interior flat & sharp while smoothly blending
// the narrow boundary to eliminate non-integer scrolling shimmer.
static inline u32 ShapeSharpWeight(u32 nFrac32)
{
    // Linear ramp over the middle 25%..75% band (effective ~2x prescale feel),
    // clamped flat outside for crisp arcade pixels.
    if (nFrac32 <= 8u)  return 0u;
    if (nFrac32 >= 24u) return 32u;
    return (nFrac32 - 8u) * 2u;
}

static inline u32 ExpandRGB565(u16 c)
{
    // 0bRRRRR_GGGGGG_BBBBB -> 0b00000_GGGGGG_00000_RRRRR_000000_BBBBB
    return (c | ((u32) c << 16)) & 0x07E0F81Fu;
}

static inline u16 PackRGB565(u32 e)
{
    e &= 0x07E0F81Fu;
    return (u16) (e | (e >> 16));
}

// Branchless 3-channel RGB565 blend for weight w in [0..32].
static inline u16 LerpRGB565(u16 a, u16 b, u32 w)
{
    if (w == 0u || a == b) return a;
    if (w == 32u) return b;
    u32 ea = ExpandRGB565(a);
    u32 eb = ExpandRGB565(b);
    return PackRGB565((ea * (32u - w) + eb * w) >> 5);
}

static inline u16 SwapRB565(u16 p)
{
    return (u16) (((p & 0x001Fu) << 11) | (p & 0x07E0u) | ((p & 0xF800u) >> 11));
}

static inline void BlitCachePrepare(
    TBlitCache *pCache,
    unsigned nSrcW,
    unsigned nSrcH,
    unsigned nDstW,
    unsigned nDstH,
    unsigned nAspectNum,
    unsigned nAspectDen,
    unsigned nFilter = VideoFilterNearest)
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
        && pCache->nAspectDen == nAspectDen
        && pCache->nFilter == nFilter)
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
    if (nScaledW > BLIT_MAX_DST_W) nScaledW = BLIT_MAX_DST_W;
    if (nScaledW == 0) nScaledW = 1;
    if (nScaledH == 0) nScaledH = 1;

    pCache->nSrcW = nSrcW;
    pCache->nSrcH = nSrcH;
    pCache->nDstW = nDstW;
    pCache->nDstH = nDstH;
    pCache->nAspectNum = nAspectNum;
    pCache->nAspectDen = nAspectDen;
    pCache->nFilter = nFilter;
    pCache->nScaledW = nScaledW;
    pCache->nScaledH = nScaledH;
    pCache->nOffsetX = (nDstW - nScaledW) / 2;
    pCache->nOffsetY = (nDstH - nScaledH) / 2;

    if (nFilter == VideoFilterNearest)
    {
        u32 nStep = (nSrcW << 16) / nScaledW;
        u32 nAcc = 0;
        for (unsigned x = 0; x < nScaledW; x++)
        {
            unsigned sx = nAcc >> 16;
            if (sx >= nSrcW) sx = nSrcW - 1;
            pCache->SrcX[x] = (u16) sx;
            pCache->SrcX1[x] = (u16) sx;
            pCache->FracX[x] = 0;
            nAcc += nStep;
        }
    }
    else
    {
        // Sample pixel centers for accurate Bilinear / Sharp Bilinear mapping.
        u32 nStep = (nSrcW << 16) / nScaledW;
        u32 nAcc = (nStep > 0x10000u) ? ((nStep - 0x10000u) >> 1) : 0u;
        boolean bSharp = (nFilter == VideoFilterSharpBilinear);

        for (unsigned x = 0; x < nScaledW; x++)
        {
            unsigned sx0 = nAcc >> 16;
            u32 nFrac = (nAcc >> 11) & 31u; // 5-bit fraction [0..31]
            if (sx0 >= nSrcW - 1)
            {
                sx0 = nSrcW - 1;
                nFrac = 0;
            }
            unsigned sx1 = (sx0 + 1 < nSrcW) ? (sx0 + 1) : sx0;
            pCache->SrcX[x] = (u16) sx0;
            pCache->SrcX1[x] = (u16) sx1;
            pCache->FracX[x] = (u8) (bSharp ? ShapeSharpWeight(nFrac) : nFrac);
            nAcc += nStep;
        }
    }
}

static inline void FilterHorizontalRow(
    u16 *pOut,
    const u16 *pSrcRow,
    const TBlitCache *pCache,
    boolean bSwapRB)
{
    unsigned nScaledW = pCache->nScaledW;
    const u16 *pX0 = pCache->SrcX;
    const u16 *pX1 = pCache->SrcX1;
    const u8 *pFX = pCache->FracX;

    if (!bSwapRB)
    {
        for (unsigned x = 0; x < nScaledW; x++)
        {
            u8 w = pFX[x];
            if (w == 0u)
                pOut[x] = pSrcRow[pX0[x]];
            else if (w == 32u)
                pOut[x] = pSrcRow[pX1[x]];
            else
                pOut[x] = LerpRGB565(pSrcRow[pX0[x]], pSrcRow[pX1[x]], w);
        }
    }
    else
    {
        for (unsigned x = 0; x < nScaledW; x++)
        {
            u8 w = pFX[x];
            if (w == 0u)
                pOut[x] = SwapRB565(pSrcRow[pX0[x]]);
            else if (w == 32u)
                pOut[x] = SwapRB565(pSrcRow[pX1[x]]);
            else
                pOut[x] = LerpRGB565(SwapRB565(pSrcRow[pX0[x]]), SwapRB565(pSrcRow[pX1[x]]), w);
        }
    }
}

static inline void BlendRowRGB565(
    u16 *pOut,
    const u16 *pRow0,
    const u16 *pRow1,
    unsigned nCount,
    u32 wY)
{
    unsigned x = 0;
#if defined(__ARM_NEON)
    const uint16_t w = (uint16_t) wY;
    const uint16_t wInv = (uint16_t) (32u - wY);
    const uint16x8_t vGMask = vdupq_n_u16(0x003Fu);
    const uint16x8_t vBMask = vdupq_n_u16(0x001Fu);

    for (; x + 8u <= nCount; x += 8u)
    {
        uint16x8_t a = vld1q_u16(pRow0 + x);
        uint16x8_t b = vld1q_u16(pRow1 + x);

        uint16x8_t ar = vshrq_n_u16(a, 11);
        uint16x8_t ag = vandq_u16(vshrq_n_u16(a, 5), vGMask);
        uint16x8_t ab = vandq_u16(a, vBMask);

        uint16x8_t br = vshrq_n_u16(b, 11);
        uint16x8_t bg = vandq_u16(vshrq_n_u16(b, 5), vGMask);
        uint16x8_t bb = vandq_u16(b, vBMask);

        uint16x8_t rr = vshrq_n_u16(vmlaq_n_u16(vmulq_n_u16(ar, wInv), br, w), 5);
        uint16x8_t rg = vshrq_n_u16(vmlaq_n_u16(vmulq_n_u16(ag, wInv), bg, w), 5);
        uint16x8_t rb = vshrq_n_u16(vmlaq_n_u16(vmulq_n_u16(ab, wInv), bb, w), 5);

        uint16x8_t out = vorrq_u16(vorrq_u16(vshlq_n_u16(rr, 11), vshlq_n_u16(rg, 5)), rb);
        vst1q_u16(pOut + x, out);
    }
#endif
    for (; x < nCount; x++)
        pOut[x] = LerpRGB565(pRow0[x], pRow1[x], wY);
}

// Fast RGB565 blit supporting Nearest, Bilinear, and Sharp Bilinear with
// cached horizontal rows and burst memcpy() into VideoCore VRAM.
static inline void BlitRGB565Fast(
    u8 *pDstBase,
    unsigned nDstPitchBytes,
    TBlitCache *pCache,
    u16 *pRowBuf,
    u16 *pHRow0,
    u16 *pHRow1,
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

    u8 *pDstRow = pDstBase + pCache->nOffsetY * nDstPitchBytes + nOffsetXBytes;

    if (pCache->nFilter == VideoFilterNearest || pHRow0 == 0 || pHRow1 == 0)
    {
        u32 nYStep = (nSrcH << 16) / nScaledH;
        u32 nYAcc = 0;
        unsigned nPrevSrcY = 0xFFFFFFFFu;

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
                        pRowBuf[x] = SwapRB565(pSrcRow[pSrcX[x]]);
                }
                nPrevSrcY = nSrcY;
            }

            memcpy(pDstRow, pRowBuf, nRowBytes);
            pDstRow += nDstPitchBytes;
        }
        return;
    }

    // Bilinear / Sharp Bilinear with cached horizontal rows (each source row
    // is horizontally filtered only ONCE even when scaled 3x-4x vertically!).
    boolean bSharp = (pCache->nFilter == VideoFilterSharpBilinear);
    u32 nYStep = (nSrcH << 16) / nScaledH;
    u32 nYAcc = (nYStep > 0x10000u) ? ((nYStep - 0x10000u) >> 1) : 0u;
    unsigned nCachedY0 = 0xFFFFFFFFu;
    unsigned nCachedY1 = 0xFFFFFFFFu;
    u16 *pActive0 = pHRow0;
    u16 *pActive1 = pHRow1;

    for (unsigned y = 0; y < nScaledH; y++)
    {
        unsigned y0 = nYAcc >> 16;
        u32 nFracY = (nYAcc >> 11) & 31u;
        if (y0 >= nSrcH - 1)
        {
            y0 = nSrcH - 1;
            nFracY = 0;
        }
        unsigned y1 = (y0 + 1 < nSrcH) ? (y0 + 1) : y0;
        u32 wY = bSharp ? ShapeSharpWeight(nFracY) : nFracY;
        nYAcc += nYStep;

        if (y0 != nCachedY0)
        {
            if (y0 == nCachedY1)
            {
                // Reuse previous row 1 as new row 0!
                u16 *pTmp = pActive0;
                pActive0 = pActive1;
                pActive1 = pTmp;
                nCachedY0 = nCachedY1;
                nCachedY1 = 0xFFFFFFFFu;
            }
            else
            {
                FilterHorizontalRow(pActive0, pSrc + y0 * nSrcPitchPixels, pCache, bSwapRB);
                nCachedY0 = y0;
            }
        }

        if (y1 != nCachedY1)
        {
            if (y1 == y0)
            {
                nCachedY1 = y0;
            }
            else
            {
                FilterHorizontalRow(pActive1, pSrc + y1 * nSrcPitchPixels, pCache, bSwapRB);
                nCachedY1 = y1;
            }
        }

        if (wY == 0u || y0 == y1)
        {
            memcpy(pDstRow, pActive0, nRowBytes);
        }
        else if (wY == 32u)
        {
            memcpy(pDstRow, pActive1, nRowBytes);
        }
        else
        {
            BlendRowRGB565(pRowBuf, pActive0, pActive1, nScaledW, wY);
            memcpy(pDstRow, pRowBuf, nRowBytes);
        }

        pDstRow += nDstPitchBytes;
    }
}

#endif

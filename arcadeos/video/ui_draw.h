#ifndef _arcadeos_ui_draw_h
#define _arcadeos_ui_draw_h

#include <circle/2dgraphics.h>
#include <circle/chargenerator.h>
#include <circle/types.h>
#include <string.h>

#include "ui_palette.h"

// Helpers de desenho para a interface ArcadeOS estilo Pandora Box.
// Mantem a paleta azul MAME (#00ADEF), cantos levemente arredondados e
// fontes escaladas nitidas (1x/2x/3x) direto no framebuffer RGB565.

static inline u16 UILogicalToRGB565(T2DColor c)
{
    u32 r = ((u32) c >> 16) & 0xFFu;
    u32 g = ((u32) c >> 8)  & 0xFFu;
    u32 b = (u32) c         & 0xFFu;
    return (u16) (((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | ((b & 0xF8u) >> 3));
}

static inline u16 UIDrawBlendRGB565(u16 c0, u16 c1, unsigned nNum, unsigned nDen)
{
    if (nDen == 0 || nNum == 0) return c0;
    if (nNum >= nDen) return c1;
    unsigned nInv = nDen - nNum;

    unsigned r0 = (c0 >> 11) & 0x1Fu;
    unsigned g0 = (c0 >> 5) & 0x3Fu;
    unsigned b0 = c0 & 0x1Fu;

    unsigned r1 = (c1 >> 11) & 0x1Fu;
    unsigned g1 = (c1 >> 5) & 0x3Fu;
    unsigned b1 = c1 & 0x1Fu;

    unsigned r = (r0 * nInv + r1 * nNum) / nDen;
    unsigned g = (g0 * nInv + g1 * nNum) / nDen;
    unsigned b = (b0 * nInv + b1 * nNum) / nDen;
    return (u16) ((r << 11) | (g << 5) | b);
}

// Calcula o recuo horizontal da linha 'y' dentro de um retangulo de altura 'h'
// com cantos arredondados de raio 'r'.
static inline unsigned UIRoundInset(unsigned y, unsigned h, unsigned r)
{
    if (r == 0 || h == 0)
        return 0;

    unsigned dist = 0;
    if (y < r)
        dist = r - 1u - y;
    else if (y + r >= h)
        dist = y - (h - r);
    else
        return 0;

    // Maior 'dx' tal que dx*dx + dist*dist <= r*r (aritmética inteira exata).
    unsigned r2 = r * r;
    unsigned d2 = dist * dist;
    if (d2 >= r2)
        return r;
    unsigned rem = r2 - d2;
    unsigned dx = 0;
    while ((dx + 1u) * (dx + 1u) <= rem)
        dx++;
    return (r > dx) ? (r - dx) : 0;
}

static inline void UIRawRoundRect(
    u8 *pBase,
    unsigned nPitchBytes,
    unsigned nScreenW,
    unsigned nScreenH,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    u16 rawColor)
{
    if (pBase == 0 || nW == 0 || nH == 0 || nX >= nScreenW || nY >= nScreenH)
        return;
    if (nX + nW > nScreenW) nW = nScreenW - nX;
    if (nY + nH > nScreenH) nH = nScreenH - nY;
    if (nRadius * 2u > nW) nRadius = nW / 2u;
    if (nRadius * 2u > nH) nRadius = nH / 2u;

    for (unsigned y = 0; y < nH; y++)
    {
        unsigned ins = UIRoundInset(y, nH, nRadius);
        if (ins * 2u >= nW)
            continue;
        u16 *pRow = (u16 *) (pBase + (nY + y) * nPitchBytes) + nX + ins;
        unsigned nSpan = nW - ins * 2u;
        for (unsigned x = 0; x < nSpan; x++)
            pRow[x] = rawColor;
    }
}

static inline void UIRawRoundGradientV(
    u8 *pBase,
    unsigned nPitchBytes,
    unsigned nScreenW,
    unsigned nScreenH,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    u16 rawTop,
    u16 rawBot)
{
    if (pBase == 0 || nW == 0 || nH == 0 || nX >= nScreenW || nY >= nScreenH)
        return;
    if (nX + nW > nScreenW) nW = nScreenW - nX;
    if (nY + nH > nScreenH) nH = nScreenH - nY;
    if (nRadius * 2u > nW) nRadius = nW / 2u;
    if (nRadius * 2u > nH) nRadius = nH / 2u;

    unsigned nDen = (nH > 1u) ? (nH - 1u) : 1u;
    for (unsigned y = 0; y < nH; y++)
    {
        unsigned ins = UIRoundInset(y, nH, nRadius);
        if (ins * 2u >= nW)
            continue;
        u16 col = UIDrawBlendRGB565(rawTop, rawBot, y, nDen);
        u16 *pRow = (u16 *) (pBase + (nY + y) * nPitchBytes) + nX + ins;
        unsigned nSpan = nW - ins * 2u;
        for (unsigned x = 0; x < nSpan; x++)
            pRow[x] = col;
    }
}

static inline void UIRawRoundOutline(
    u8 *pBase,
    unsigned nPitchBytes,
    unsigned nScreenW,
    unsigned nScreenH,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    u16 rawColor)
{
    if (pBase == 0 || nW == 0 || nH == 0 || nX >= nScreenW || nY >= nScreenH)
        return;
    if (nX + nW > nScreenW) nW = nScreenW - nX;
    if (nY + nH > nScreenH) nH = nScreenH - nY;
    if (nRadius * 2u > nW) nRadius = nW / 2u;
    if (nRadius * 2u > nH) nRadius = nH / 2u;

    for (unsigned y = 0; y < nH; y++)
    {
        unsigned ins = UIRoundInset(y, nH, nRadius);
        if (ins * 2u >= nW)
            continue;
        u16 *pRow = (u16 *) (pBase + (nY + y) * nPitchBytes) + nX;
        unsigned nLeft = ins;
        unsigned nRight = nW - 1u - ins;

        if (y == 0 || y + 1u == nH)
        {
            for (unsigned x = nLeft; x <= nRight; x++)
                pRow[x] = rawColor;
        }
        else
        {
            unsigned insPrev = UIRoundInset(y - 1u, nH, nRadius);
            unsigned insNext = UIRoundInset(y + 1u, nH, nRadius);
            unsigned nEdgeW = insPrev;
            if (insNext > nEdgeW) nEdgeW = insNext;
            unsigned nEdgeSpan = (nEdgeW > ins) ? (nEdgeW - ins) : 1u;
            unsigned nMaxLeft = nLeft + nEdgeSpan - 1u;
            if (nMaxLeft > nRight) nMaxLeft = nRight;
            for (unsigned x = nLeft; x <= nMaxLeft; x++)
                pRow[x] = rawColor;
            unsigned nMinRight = (nRight + 1u > nEdgeSpan) ? (nRight - (nEdgeSpan - 1u)) : nLeft;
            if (nMinRight < nLeft) nMinRight = nLeft;
            for (unsigned x = nMinRight; x <= nRight; x++)
                pRow[x] = rawColor;
        }
    }
}

static inline void UIDrawGradientV(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    T2DColor cTop,
    T2DColor cBot)
{
    u8 *pBuf = (u8 *) Graphics.GetBuffer();
    if (pBuf == 0)
    {
        Graphics.DrawRect(nX, nY, nW, nH, cTop);
        return;
    }
    unsigned nSW = Graphics.GetWidth();
    UIRawRoundGradientV(pBuf, nSW * 2u, nSW, Graphics.GetHeight(),
                        nX, nY, nW, nH, 0u,
                        UILogicalToRGB565(cTop), UILogicalToRGB565(cBot));
}

static inline void UIDrawRoundRect(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    T2DColor Color)
{
    u8 *pBuf = (u8 *) Graphics.GetBuffer();
    if (pBuf == 0)
    {
        Graphics.DrawRect(nX, nY, nW, nH, Color);
        return;
    }
    unsigned nSW = Graphics.GetWidth();
    UIRawRoundRect(pBuf, nSW * 2u, nSW, Graphics.GetHeight(),
                   nX, nY, nW, nH, nRadius, UILogicalToRGB565(Color));
}

static inline void UIDrawRoundGradientV(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    T2DColor cTop,
    T2DColor cBot)
{
    u8 *pBuf = (u8 *) Graphics.GetBuffer();
    if (pBuf == 0)
    {
        Graphics.DrawRect(nX, nY, nW, nH, cTop);
        return;
    }
    unsigned nSW = Graphics.GetWidth();
    UIRawRoundGradientV(pBuf, nSW * 2u, nSW, Graphics.GetHeight(),
                        nX, nY, nW, nH, nRadius,
                        UILogicalToRGB565(cTop), UILogicalToRGB565(cBot));
}

static inline void UIDrawRoundOutline(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    unsigned nRadius,
    T2DColor Color)
{
    u8 *pBuf = (u8 *) Graphics.GetBuffer();
    if (pBuf == 0)
    {
        Graphics.DrawRectOutline(nX, nY, nW, nH, Color);
        return;
    }
    unsigned nSW = Graphics.GetWidth();
    UIRawRoundOutline(pBuf, nSW * 2u, nSW, Graphics.GetHeight(),
                      nX, nY, nW, nH, nRadius, UILogicalToRGB565(Color));
}

static inline void UIDrawTextScaled(
    C2DGraphics &Graphics,
    int nX,
    int nY,
    T2DColor Color,
    const char *pText,
    unsigned nScale,
    C2DGraphics::TTextAlign Align = C2DGraphics::AlignLeft)
{
    if (pText == 0 || pText[0] == '\0' || nScale == 0)
        return;

    if (nScale == 1)
    {
        if (nX >= 0 && nY >= 0)
            Graphics.DrawText((unsigned) nX, (unsigned) nY, Color, pText, Align);
        return;
    }

    static CCharGenerator s_CharGen;
    unsigned nBaseW = s_CharGen.GetCharWidth();
    unsigned nBaseH = s_CharGen.GetCharHeight();
    unsigned nGlyphW = nBaseW * nScale;
    unsigned nLen = strlen(pText);
    unsigned nTextW = nLen * nGlyphW;

    int nStartX = nX;
    if (Align == C2DGraphics::AlignCenter)
        nStartX = nX - (int) (nTextW / 2);
    else if (Align == C2DGraphics::AlignRight)
        nStartX = nX - (int) nTextW;

    int nScreenW = (int) Graphics.GetWidth();
    int nScreenH = (int) Graphics.GetHeight();
    u16 *pBuf = (u16 *) Graphics.GetBuffer();
    if (pBuf == 0)
    {
        Graphics.DrawText(
            (nStartX > 0) ? (unsigned) nStartX : 0u,
            (nY > 0) ? (unsigned) nY : 0u,
            Color,
            pText,
            C2DGraphics::AlignLeft);
        return;
    }

    u16 rawColor = UILogicalToRGB565(Color);

    for (unsigned i = 0; i < nLen; i++)
    {
        int nCharX = nStartX + (int) (i * nGlyphW);
        if (nCharX >= nScreenW)
            break;
        if (nCharX + (int) nGlyphW <= 0)
            continue;

        char ch = pText[i];
        for (unsigned py = 0; py < nBaseH; py++)
        {
            CCharGenerator::TPixelLine Line = s_CharGen.GetPixelLine(ch, py);
            if (Line == 0)
                continue;

            int nDstY0 = nY + (int) (py * nScale);
            for (unsigned px = 0; px < nBaseW; px++)
            {
                if (!s_CharGen.GetPixel(px, Line))
                    continue;

                int nDstX0 = nCharX + (int) (px * nScale);
                for (unsigned sy = 0; sy < nScale; sy++)
                {
                    int dy = nDstY0 + (int) sy;
                    if (dy < 0 || dy >= nScreenH)
                        continue;
                    u16 *pRow = pBuf + (unsigned) dy * (unsigned) nScreenW;
                    for (unsigned sx = 0; sx < nScale; sx++)
                    {
                        int dx = nDstX0 + (int) sx;
                        if (dx >= 0 && dx < nScreenW)
                            pRow[dx] = rawColor;
                    }
                }
            }
        }
    }
}

static inline void UIDrawTextFit(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nMaxW,
    T2DColor Color,
    const char *pText,
    unsigned nScale,
    C2DGraphics::TTextAlign Align = C2DGraphics::AlignLeft)
{
    if (pText == 0 || nMaxW == 0 || nScale == 0)
        return;

    unsigned nCharW = 8u * nScale;
    unsigned nMaxChars = nMaxW / nCharW;
    if (nMaxChars == 0)
        return;

    char Buf[128];
    if (nMaxChars >= sizeof(Buf))
        nMaxChars = sizeof(Buf) - 1;

    unsigned nLen = strlen(pText);
    if (nLen <= nMaxChars)
    {
        strncpy(Buf, pText, sizeof(Buf) - 1);
        Buf[sizeof(Buf) - 1] = '\0';
    }
    else if (nMaxChars > 3)
    {
        memcpy(Buf, pText, nMaxChars - 3);
        Buf[nMaxChars - 3] = '.';
        Buf[nMaxChars - 2] = '.';
        Buf[nMaxChars - 1] = '.';
        Buf[nMaxChars] = '\0';
    }
    else
    {
        memcpy(Buf, pText, nMaxChars);
        Buf[nMaxChars] = '\0';
    }

    UIDrawTextScaled(Graphics, (int) nX, (int) nY, Color, Buf, nScale, Align);
}

static inline void UIDrawPill(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH,
    T2DColor BgColor,
    T2DColor BorderColor,
    T2DColor TextColor,
    const char *pText,
    unsigned nScale)
{
    unsigned nR = (nH >= 18u) ? 6u : 4u;
    UIDrawRoundRect(Graphics, nX, nY, nW, nH, nR, BgColor);
    UIDrawRoundOutline(Graphics, nX, nY, nW, nH, nR, BorderColor);
    unsigned nTextH = 16u * nScale;
    int nTextY = (int) nY + (int) ((nH > nTextH) ? ((nH - nTextH) / 2u) : 0u);
    UIDrawTextScaled(
        Graphics,
        (int) (nX + nW / 2u),
        nTextY,
        TextColor,
        pText,
        nScale,
        C2DGraphics::AlignCenter);
}

#endif

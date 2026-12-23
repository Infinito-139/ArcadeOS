#include "zipreader.h"

#include <stdint.h>

static const char FromZipReader[] = "ZIP";

static const DWORD ZIP_EOCD_SIGNATURE = 0x06054B50;
static const DWORD ZIP_CENTRAL_SIGNATURE = 0x02014B50;

static const unsigned ZIP_EOCD_SIZE = 22;
static const unsigned ZIP_CENTRAL_SIZE = 46;
static const unsigned ZIP_MAX_ENTRIES = 128;
static const unsigned ZIP_MAX_FILENAME = 255;
static const unsigned ZIP_SEARCH_BUFFER = 1024;

CZipReader::CZipReader(CLogger *pLogger)
:
    m_pLogger(pLogger)
{
}

WORD CZipReader::Read16(const BYTE *pData)
{
    return (WORD) (
        (unsigned) pData[0] |
        ((unsigned) pData[1] << 8));
}

DWORD CZipReader::Read32(const BYTE *pData)
{
    return (DWORD) (
        (unsigned) pData[0] |
        ((unsigned) pData[1] << 8) |
        ((unsigned) pData[2] << 16) |
        ((unsigned) pData[3] << 24));
}

boolean CZipReader::ReadAt(
    FIL *pFile,
    FSIZE_t Offset,
    void *pBuffer,
    UINT nSize)
{
    if (f_lseek(pFile, Offset) != FR_OK)
        return FALSE;

    UINT nRead = 0;

    if (f_read(pFile, pBuffer, nSize, &nRead) != FR_OK)
        return FALSE;

    return nRead == nSize;
}

boolean CZipReader::FindEndRecord(
    FIL *pFile,
    FSIZE_t FileSize,
    FSIZE_t *pEndOffset,
    BYTE *pRecord)
{
    if (FileSize < ZIP_EOCD_SIZE)
        return FALSE;

    BYTE Buffer[ZIP_SEARCH_BUFFER];
    FSIZE_t Cursor = FileSize;

    while (Cursor > 0)
    {
        FSIZE_t Start = Cursor > sizeof(Buffer)
            ? Cursor - sizeof(Buffer) : 0;

        UINT nLength = (UINT) (Cursor - Start);

        if (!ReadAt(pFile, Start, Buffer, nLength))
            return FALSE;

        if (nLength >= ZIP_EOCD_SIZE)
        {
            int i = (int) nLength - (int) ZIP_EOCD_SIZE;

            for (; i >= 0; i--)
            {
                if (Read32(&Buffer[i]) != ZIP_EOCD_SIGNATURE)
                    continue;

                WORD CommentLength = Read16(&Buffer[i + 20]);

                uint64_t AbsoluteEnd =
                    (uint64_t) Start + (unsigned) i +
                    ZIP_EOCD_SIZE + CommentLength;

                if (AbsoluteEnd != FileSize)
                    continue;

                *pEndOffset = Start + (unsigned) i;

                for (unsigned j = 0; j < ZIP_EOCD_SIZE; j++)
                    pRecord[j] = Buffer[i + j];

                return TRUE;
            }
        }

        if (Start == 0)
            break;

        // Tres bytes de sobreposicao entre blocos.
        Cursor = Start + 3;
    }

    return FALSE;
}

boolean CZipReader::Inspect(
    const char *pPath,
    unsigned *pEntryCount,
    TZipInventory *pInventory,
    unsigned nFileIndex)
{
    if (pEntryCount != 0)
        *pEntryCount = 0;

    if (pPath == 0 ||
        pPath[0] == '\0' ||
        pInventory == 0 ||
        nFileIndex >= ZIP_INVENTORY_MAX_FILES ||
        nFileIndex != pInventory->nFileCount ||
        pInventory->nEntryCount > ZIP_INVENTORY_MAX_ENTRIES)
        return FALSE;

    TZipFileRecord *pFileRecord =
        &pInventory->Files[nFileIndex];

    pFileRecord->nEntryCount = 0;
    pFileRecord->bValid = FALSE;

    unsigned PathLength = 0;

    while (pPath[PathLength] != '\0')
    {
        if (PathLength >= ZIP_INVENTORY_PATH_SIZE - 1)
            return FALSE;

        pFileRecord->Path[PathLength] = pPath[PathLength];
        PathLength++;
    }

    pFileRecord->Path[PathLength] = '\0';

    unsigned InventoryStart = pInventory->nEntryCount;
    unsigned nStored = 0;
    boolean bCapacityExceeded = FALSE;

    FIL File;
    FRESULT Result = f_open(&File, pPath, FA_READ);

    if (Result != FR_OK)
    {
        m_pLogger->Write(
            FromZipReader,
            LogWarning,
            "Cannot open ZIP: %s (error %d)",
            pPath,
            (int) Result);
        return FALSE;
    }

    boolean bValid = FALSE;
    FSIZE_t FileSize = f_size(&File);
    FSIZE_t EndOffset = 0;
    BYTE EndRecord[ZIP_EOCD_SIZE];

    if (!FindEndRecord(
            &File,
            FileSize,
            &EndOffset,
            EndRecord))
    {
        m_pLogger->Write(
            FromZipReader,
            LogWarning,
            "Invalid ZIP or EOCD not found: %s",
            pPath);
    }
    else
    {
        WORD DiskNumber = Read16(&EndRecord[4]);
        WORD CentralDisk = Read16(&EndRecord[6]);
        WORD EntriesOnDisk = Read16(&EndRecord[8]);
        WORD TotalEntries = Read16(&EndRecord[10]);
        DWORD CentralSize = Read32(&EndRecord[12]);
        DWORD CentralOffset = Read32(&EndRecord[16]);

        if (DiskNumber != 0 ||
            CentralDisk != 0 ||
            EntriesOnDisk != TotalEntries)
        {
            m_pLogger->Write(
                FromZipReader,
                LogWarning,
                "Multi-disk ZIP not supported: %s",
                pPath);
        }
        else if (TotalEntries == 0xFFFF ||
                 CentralSize == 0xFFFFFFFF ||
                 CentralOffset == 0xFFFFFFFF)
        {
            m_pLogger->Write(
                FromZipReader,
                LogWarning,
                "ZIP64 archive not supported: %s",
                pPath);
        }
        else if (TotalEntries > ZIP_MAX_ENTRIES ||
                 (uint64_t) CentralOffset + CentralSize > EndOffset)
        {
            m_pLogger->Write(
                FromZipReader,
                LogWarning,
                "ZIP central directory invalid or too large: %s",
                pPath);
        }
        else
        {
            uint64_t Position = CentralOffset;
            uint64_t CentralEnd =
                (uint64_t) CentralOffset + CentralSize;

            unsigned nListed = 0;
            bValid = TRUE;

            for (unsigned Entry = 0;
                 Entry < TotalEntries;
                 Entry++)
            {
                BYTE Header[ZIP_CENTRAL_SIZE];

                if (Position + ZIP_CENTRAL_SIZE > CentralEnd ||
                    !ReadAt(
                        &File,
                        (FSIZE_t) Position,
                        Header,
                        ZIP_CENTRAL_SIZE))
                {
                    bValid = FALSE;
                    break;
                }

                if (Read32(Header) != ZIP_CENTRAL_SIGNATURE)
                {
                    bValid = FALSE;
                    break;
                }

                WORD Flags = Read16(&Header[8]);
                WORD Method = Read16(&Header[10]);
                DWORD CRC32 = Read32(&Header[16]);
                DWORD CompressedSize = Read32(&Header[20]);
                DWORD UncompressedSize = Read32(&Header[24]);
                WORD NameLength = Read16(&Header[28]);
                WORD ExtraLength = Read16(&Header[30]);
                WORD CommentLength = Read16(&Header[32]);
                WORD StartDisk = Read16(&Header[34]);
                DWORD LocalOffset = Read32(&Header[42]);

                uint64_t NextPosition =
                    Position + ZIP_CENTRAL_SIZE +
                    NameLength + ExtraLength + CommentLength;

                if (NameLength == 0 ||
                    NameLength > ZIP_MAX_FILENAME ||
                    NextPosition > CentralEnd ||
                    StartDisk != 0 ||
                    CompressedSize == 0xFFFFFFFF ||
                    UncompressedSize == 0xFFFFFFFF ||
                    LocalOffset == 0xFFFFFFFF)
                {
                    bValid = FALSE;
                    break;
                }

                char Filename[ZIP_MAX_FILENAME + 1];

                if (!ReadAt(
                        &File,
                        (FSIZE_t) (Position + ZIP_CENTRAL_SIZE),
                        Filename,
                        NameLength))
                {
                    bValid = FALSE;
                    break;
                }

                Filename[NameLength] = '\0';

                // Ler e validar o cabecalho local da entrada.
                BYTE LocalHeader[30];

                if (!ReadAt(
                        &File,
                        (FSIZE_t) LocalOffset,
                        LocalHeader,
                        sizeof(LocalHeader)) ||
                    Read32(LocalHeader) != 0x04034B50)
                {
                    bValid = FALSE;
                    break;
                }

                WORD LocalFlags = Read16(&LocalHeader[6]);
                WORD LocalMethod = Read16(&LocalHeader[8]);
                WORD LocalNameLength = Read16(&LocalHeader[26]);
                WORD LocalExtraLength = Read16(&LocalHeader[28]);

                uint64_t DataOffset =
                    (uint64_t) LocalOffset + sizeof(LocalHeader) +
                    LocalNameLength + LocalExtraLength;

                if (LocalOffset > CentralOffset ||
                    sizeof(LocalHeader) > CentralOffset - LocalOffset ||
                    LocalNameLength != NameLength ||
                    LocalMethod != Method ||
                    LocalFlags != Flags ||
                    DataOffset > CentralOffset ||
                    CompressedSize > CentralOffset - DataOffset)
                {
                    bValid = FALSE;
                    break;
                }

                char LocalFilename[ZIP_MAX_FILENAME];

                if (!ReadAt(
                        &File,
                        (FSIZE_t) (LocalOffset + sizeof(LocalHeader)),
                        LocalFilename,
                        LocalNameLength))
                {
                    bValid = FALSE;
                    break;
                }

                for (unsigned i = 0; i < NameLength; i++)
                {
                    if (LocalFilename[i] != Filename[i])
                    {
                        bValid = FALSE;
                        break;
                    }
                }

                if (!bValid)
                    break;

                if (pInventory->nEntryCount <
                    ZIP_INVENTORY_MAX_ENTRIES)
                {
                    TZipEntryRecord *pRecord =
                        &pInventory->Entries[pInventory->nEntryCount];

                    pRecord->nFileIndex = nFileIndex;

                    for (unsigned i = 0; i < NameLength; i++)
                        pRecord->Name[i] = Filename[i];

                    pRecord->Name[NameLength] = '\0';
                    pRecord->Method = Method;
                    pRecord->CRC32 = CRC32;
                    pRecord->CompressedSize = CompressedSize;
                    pRecord->UncompressedSize = UncompressedSize;
                    pRecord->DataOffset = (DWORD) DataOffset;
                    pRecord->bEncrypted = (Flags & 1) != 0;

                    pInventory->nEntryCount++;
                    nStored++;
                }
                else
                {
                    bCapacityExceeded = TRUE;
                }

                const char *pMethodName =
                    Method == 0 ? "STORE" :
                    Method == 8 ? "DEFLATE" : "UNSUPPORTED";

                m_pLogger->Write(
                    FromZipReader,
                    LogNotice,
                    "ZIP: %s C:%u U:%u M:%s",
                    Filename,
                    (unsigned) CompressedSize,
                    (unsigned) UncompressedSize,
                    pMethodName);

                m_pLogger->Write(
                    FromZipReader,
                    LogNotice,
                    "ZIP: CRC:%08X DATA:%u%s",
                    (unsigned) CRC32,
                    (unsigned) DataOffset,
                    (Flags & 1) ? " ENCRYPTED" : "");

                Position = NextPosition;
                nListed++;
            }

            // A Central Directory deve terminar exatamente
            // apos a ultima entrada declarada.
            if (bValid && Position != CentralEnd)
                bValid = FALSE;

            if (!bValid)
            {
                pInventory->nEntryCount = InventoryStart;
                pFileRecord->nEntryCount = 0;
                pFileRecord->bValid = FALSE;

                m_pLogger->Write(
                    FromZipReader,
                    LogWarning,
                    "Invalid ZIP central directory: %s",
                    pPath);
            }
            else
            {
                pFileRecord->nEntryCount = nStored;
                pFileRecord->bValid = TRUE;

                if (bCapacityExceeded)
                    pInventory->bTruncated = TRUE;

                if (pEntryCount != 0)
                    *pEntryCount = nListed;

                m_pLogger->Write(
                    FromZipReader,
                    LogNotice,
                    "ZIP inspected: %u entries, %u listed: %s",
                    (unsigned) TotalEntries,
                    nListed,
                    pPath);
            }
        }
    }

    f_close(&File);
    return bValid;
}

boolean CZipReader::ExtractStored(
    const TZipInventory *pInventory,
    unsigned nEntryIndex,
    TZipDataCallback pCallback,
    void *pContext)
{
    if (pInventory == 0 || pCallback == 0)
        return FALSE;

    if (pInventory->nFileCount > ZIP_INVENTORY_MAX_FILES
        || pInventory->nEntryCount > ZIP_INVENTORY_MAX_ENTRIES
        || nEntryIndex >= pInventory->nEntryCount)
        return FALSE;

    const TZipEntryRecord *pEntry =
        &pInventory->Entries[nEntryIndex];

    if (pEntry->nFileIndex >= pInventory->nFileCount)
        return FALSE;

    const TZipFileRecord *pFileRecord =
        &pInventory->Files[pEntry->nFileIndex];

    if (!pFileRecord->bValid)
        return FALSE;

    unsigned PathLength = 0;

    while (PathLength < ZIP_INVENTORY_PATH_SIZE
           && pFileRecord->Path[PathLength] != '\0')
    {
        PathLength++;
    }

    if (PathLength == 0 || PathLength >= ZIP_INVENTORY_PATH_SIZE)
        return FALSE;

    if (pEntry->bEncrypted || pEntry->Method != 0)
        return FALSE;

    if (pEntry->CompressedSize != pEntry->UncompressedSize)
        return FALSE;

    FIL File;

    FRESULT Result = f_open(
        &File,
        pFileRecord->Path,
        FA_READ);

    if (Result != FR_OK)
    {
        m_pLogger->Write(
            FromZipReader,
            LogWarning,
            "ZIP extract: open failed (%u)",
            (unsigned) Result);

        return FALSE;
    }

    boolean bSuccess = FALSE;

    FSIZE_t FileSize = f_size(&File);

    uint64_t DataEnd =
        (uint64_t) pEntry->DataOffset
        + (uint64_t) pEntry->CompressedSize;

    if (DataEnd <= (uint64_t) FileSize
        && f_lseek(&File, (FSIZE_t) pEntry->DataOffset) == FR_OK)
    {
        BYTE Buffer[1024];

        DWORD CRC = 0xFFFFFFFF;
        DWORD Remaining = pEntry->CompressedSize;

        bSuccess = TRUE;

        while (Remaining > 0)
        {
            UINT Request = Remaining > sizeof(Buffer)
                ? (UINT) sizeof(Buffer)
                : (UINT) Remaining;

            UINT BytesRead = 0;

            Result = f_read(
                &File,
                Buffer,
                Request,
                &BytesRead);

            if (Result != FR_OK || BytesRead != Request)
            {
                bSuccess = FALSE;
                break;
            }

            for (UINT i = 0; i < BytesRead; i++)
            {
                CRC ^= Buffer[i];

                for (unsigned Bit = 0; Bit < 8; Bit++)
                {
                    CRC = (CRC >> 1)
                        ^ ((CRC & 1) ? 0xEDB88320 : 0);
                }
            }

            if (!pCallback(pContext, Buffer, BytesRead))
            {
                bSuccess = FALSE;
                break;
            }

            Remaining -= BytesRead;
        }

        CRC ^= 0xFFFFFFFF;

        if (bSuccess && CRC != pEntry->CRC32)
            bSuccess = FALSE;
    }

    f_close(&File);

    if (bSuccess)
    {
        m_pLogger->Write(
            FromZipReader,
            LogNotice,
            "ZIP extracted: entry %u, size %u",
            nEntryIndex,
            (unsigned) pEntry->UncompressedSize);
    }
    else
    {
        m_pLogger->Write(
            FromZipReader,
            LogWarning,
            "ZIP extraction failed: entry %u",
            nEntryIndex);
    }

    return bSuccess;
}

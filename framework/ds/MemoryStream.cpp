//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: Memory Stream
//////////////////////////////////////////////////////////////////////////////////

#include "core/core_common.h"
#include "MemoryStream.h"
#include "utils/CRC32.h"

static constexpr VSSize VSTREAM_GRANULARITY = 1024 * 4;	// 4kb

// prints string to stream
void IFileStream::PrintF(const char* pFmt, ...)
{
	va_list	argptr;

	va_start (argptr,pFmt);
	EqStringRef str = EqString::FormatV(pFmt, argptr);
	va_end (argptr);

	Write(str.GetData(), 1, str.Length());
}

//--------------------------
// CMemoryStream - File stream
//--------------------------

CMemoryStream::CMemoryStream(CMemoryStream&& other)
	 : m_sl(other.m_sl)
	, m_start(other.m_start)
	, m_currentPtr(other.m_currentPtr)
	, m_writeTop(other.m_writeTop)
	, m_allocatedSize(other.m_allocatedSize)
	, m_openFlags(other.m_openFlags)
	, m_ownBuffer(other.m_ownBuffer)
{
	other.m_start = nullptr;
	other.m_currentPtr = nullptr;
	other.m_writeTop = 0;
	other.m_allocatedSize = 0;
	other.m_openFlags = 0;
	other.m_ownBuffer = false;
}


CMemoryStream& CMemoryStream::operator=(CMemoryStream&& other)
{
	m_sl = other.m_sl;
	m_start = other.m_start;
	m_currentPtr = other.m_currentPtr;
	m_writeTop = other.m_writeTop;
	m_allocatedSize = other.m_allocatedSize;
	m_openFlags = other.m_openFlags;
	m_ownBuffer = other.m_ownBuffer;
	other.m_start = nullptr;
	other.m_currentPtr = nullptr;
	other.m_writeTop = 0;
	other.m_allocatedSize = 0;
	other.m_openFlags = 0;
	other.m_ownBuffer = false;
	return *this;
}

CMemoryStream::CMemoryStream(PPSourceLine sl)
	: m_sl(sl)
{
}

// destroys stream data
CMemoryStream::~CMemoryStream()
{
	Close(true);
}

// reads data from virtual stream
VSSize CMemoryStream::Read(void *dest, VSSize count, VSSize size)
{
	ASSERT_MSG(m_openFlags & FS_OPEN_READ, "Stream must be open for READ");

	const VSSize numBytesToRead = size * count;
	const VSSize curPos = Tell();
	ASSERT_MSG(curPos + numBytesToRead <= m_allocatedSize, "Reading more than CMemoryStream has (expected capacity %d, has %d)", curPos + numBytesToRead, m_allocatedSize);

	const VSSize readBytes = maMin(static_cast<VSSize>(curPos + numBytesToRead), static_cast<VSSize>(m_allocatedSize)) - curPos;
	if(readBytes <= 0)
		return 0;

	memcpy(dest, m_currentPtr, readBytes);
	m_currentPtr += readBytes;

	return readBytes / size;
}

// writes data to virtual stream
VSSize CMemoryStream::Write(const void *src, VSSize count, VSSize size)
{
	ASSERT_MSG(m_openFlags & FS_OPEN_WRITE, "Stream must be open for WRITE");

	const VSSize numBytesToWrite = size * count;
	if (numBytesToWrite <= 0)
		return 0;

	const VSSize currentPos = Tell();

	if(currentPos + numBytesToWrite > m_allocatedSize)
	{
		// grows by a half at least: a long stream written in small parts is not copied whole every few kilobytes
		VSSize newSize = maMax(currentPos + numBytesToWrite, m_allocatedSize + m_allocatedSize / 2) + VSTREAM_GRANULARITY - 1;
		newSize -= newSize % VSTREAM_GRANULARITY;

		ReAllocate( newSize );
	}

	// copy memory
	memcpy(m_currentPtr, src, numBytesToWrite);
	m_currentPtr += numBytesToWrite;
	
	const VSSize newSize = m_currentPtr - m_start;
	ASSERT(newSize >= 0);

	m_writeTop = maMax(m_writeTop, newSize);
	return count;
}

// seeks pointer to position
VSSize CMemoryStream::Seek(int64 nOffset, EFileStreamSeek seekType)
{
	ASSERT_MSG(m_openFlags != 0, "Stream must be open");

	switch(seekType)
	{
		case FS_SEEK_SET:
			m_currentPtr = m_start + nOffset;
			break;
		case FS_SEEK_CUR:
			m_currentPtr = m_currentPtr + nOffset;
			break;
		case FS_SEEK_END:
			m_currentPtr = m_start + m_writeTop + nOffset;
			break;
	}

	m_writeTop = maMax(m_writeTop, m_currentPtr - m_start);

	return Tell();
}

// returns current pointer position
VSSize CMemoryStream::Tell() const
{
	return m_currentPtr - m_start;
}

VSSize CMemoryStream::GetSize() const
{
	return m_writeTop;
}

// opens stream, if this is a file, data is filename
bool CMemoryStream::Open(int openFlags, ubyte* data, VSSize dataSize)
{
	if(openFlags == FS_OPEN_READ && !data)
	{
		ASSERT_MSG(dataSize > 0, "NULL data for read-only memory stream");
		return false;
	}
	
	ASSERT(dataSize >= 0);
	ASSERT_MSG(m_openFlags == 0, "Stream is already open");

	if (m_ownBuffer && data != nullptr)
		Close(true);

	m_ownBuffer = (data == nullptr);
	m_openFlags = openFlags;
	m_writeTop = ((openFlags & FS_OPEN_READ) && data) ? dataSize : 0;

	if (m_ownBuffer)
	{
		ReAllocate(dataSize);
	}
	else
	{
		m_start = m_currentPtr = data;
		m_allocatedSize = dataSize;
	}

	return true;
}

bool CMemoryStream::Open(const ubyte* data, VSSize dataSize)
{
	if (!data || !dataSize)
		return false;

	ASSERT(dataSize >= 0);
	ASSERT_MSG(m_openFlags == 0, "Stream is already open");

	if (m_ownBuffer)
		Close(true);

	m_ownBuffer = false;
	m_openFlags = FS_OPEN_READ;
	m_writeTop = dataSize;

	m_start = m_currentPtr = const_cast<ubyte*>(data);
	m_allocatedSize = dataSize;

	return true;
}

// closes stream
void CMemoryStream::Close(bool deallocate)
{
	if(deallocate)
	{
		if (m_ownBuffer)
			PPFree(m_start);
		m_start = nullptr;
		m_allocatedSize = 0;
		m_ownBuffer = false;
	}
	m_currentPtr = m_start;
	m_writeTop = 0;
	m_openFlags = 0;
}

// flushes stream, doesn't affects on memory stream
bool CMemoryStream::Flush()
{
	return true;
}

// reallocates memory
void CMemoryStream::ReAllocate(VSSize newSize)
{
	if(newSize == m_allocatedSize)
		return;

	// don't reallocate existing buffer
	if (!m_ownBuffer)
	{
		ASSERT_FAIL("CMemoryStream reallocate called when not owning buffer");
		return;
	}
	
	const VSSize curPos = Tell();
	m_start = (ubyte*)PPDReAlloc(m_start, newSize, m_sl);
	ASSERT_MSG(m_start, "CMemoryStream reallocate failed!");

	m_allocatedSize = newSize;
	m_currentPtr = m_start + curPos;
}

// resizes buffer to specified size
void CMemoryStream::ShrinkBuffer(VSSize size)
{
	if(size < m_allocatedSize)
	{
		ReAllocate(size);

		if (size < m_writeTop)
			m_writeTop = size;
	}
}

// writes constents of this stream into the other stream
void CMemoryStream::WriteToStream(IFileStream* stream, VSSize maxSize) const
{
	ASSERT(stream);
	stream->Write(m_start, 1, maMin(maxSize > 0 ? maxSize : std::numeric_limits<VSSize>::max(), m_writeTop));
}

// reads other stream into this one
bool CMemoryStream::AppendStream(IFileStream* stream, VSSize maxSize)
{
	ASSERT(stream);
	ASSERT_MSG(m_openFlags & FS_OPEN_WRITE, "Stream must be open for WRITE");

	const VSSize resetPos = stream->Tell();
	const VSSize readSize = maMin(maxSize > 0 ? maxSize : std::numeric_limits<VSSize>::max(), stream->GetSize() - resetPos);
	
	m_writeTop = maMax(Tell() + readSize, m_writeTop);
	ReAllocate(m_writeTop + 16);

	// read to me
	stream->Read(m_currentPtr, readSize, 1);
	stream->Seek(resetPos, FS_SEEK_SET);
	m_currentPtr += readSize;

	// let user seek this stream after
	return true;
}

uint32 CMemoryStream::GetCRC32() const
{
	return CRC32_BlockChecksum(m_start, m_writeTop);
}

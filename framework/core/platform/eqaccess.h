//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2026
//////////////////////////////////////////////////////////////////////////////////
// Description: Detection of data races with asserts
//////////////////////////////////////////////////////////////////////////////////

#pragma once

// Marks accesses to the data that must not be changed while another thread uses it:
//
//	MT_ACCESS_DETECTOR(m_itemsAccess);	// next to the data
//
//	MT_READ(m_itemsAccess);				// until the end of the scope
//	MT_WRITE(m_itemsAccess);
//
// It is not a lock. It asserts when a write really overlaps with an access of another thread, so the markers
// should cover the whole work with the data. Accesses of one thread can be nested, except a write inside of a read.
// Compiled out together with the asserts.

#ifdef USE_ASSERTS

namespace Threading
{

class CEqAccessDetector
{
public:
	// return the name of the access they conflict with or nullptr
	const char*	BeginRead(const char* name) const;
	const char*	BeginWrite(const char* name) const;

	void		EndRead() const;
	void		EndWrite() const;

private:
	mutable volatile uint64			m_writeThreadId{ 0 };
	mutable volatile int			m_readers{ 0 };
	mutable int						m_writeDepth{ 0 };		// changed only by the writing thread
	mutable const char* volatile	m_readName{ "" };
	mutable const char* volatile	m_writeName{ "" };
};

class CEqScopedReadAccess
{
public:
	CEqScopedReadAccess(const CEqAccessDetector& detector, const char* name)
		: m_detector(detector), m_conflict(detector.BeginRead(name)) {}
	~CEqScopedReadAccess() { m_detector.EndRead(); }

	CEqScopedReadAccess(const CEqScopedReadAccess&) = delete;
	CEqScopedReadAccess& operator=(const CEqScopedReadAccess&) = delete;

	const char*	GetConflict() const { return m_conflict; }
private:
	const CEqAccessDetector&	m_detector;
	const char*					m_conflict;
};

class CEqScopedWriteAccess
{
public:
	CEqScopedWriteAccess(const CEqAccessDetector& detector, const char* name)
		: m_detector(detector), m_conflict(detector.BeginWrite(name)) {}
	~CEqScopedWriteAccess() { m_detector.EndWrite(); }

	CEqScopedWriteAccess(const CEqScopedWriteAccess&) = delete;
	CEqScopedWriteAccess& operator=(const CEqScopedWriteAccess&) = delete;

	const char*	GetConflict() const { return m_conflict; }
private:
	const CEqAccessDetector&	m_detector;
	const char*					m_conflict;
};

//-------------------------------------------------------

inline const char* CEqAccessDetector::BeginRead(const char* name) const
{
	Atomic::Store(m_readName, name);
	Atomic::Increment(m_readers);

	const uint64 writeThreadId = Atomic::Load(m_writeThreadId);
	if (writeThreadId != 0 && writeThreadId != static_cast<uint64>(GetCurrentThreadID()))
		return Atomic::Load(m_writeName);
	return nullptr;
}

inline void CEqAccessDetector::EndRead() const
{
	Atomic::Decrement(m_readers);
}

inline const char* CEqAccessDetector::BeginWrite(const char* name) const
{
	const uint64 threadId = static_cast<uint64>(GetCurrentThreadID());
	const uint64 writeThreadId = Atomic::CompareExchange(m_writeThreadId, static_cast<uint64>(0), threadId);
	if (writeThreadId != 0 && writeThreadId != threadId)
		return Atomic::Load(m_writeName);

	if (writeThreadId == 0)
		Atomic::Store(m_writeName, name);
	++m_writeDepth;

	if (Atomic::Load(m_readers) > 0)
		return Atomic::Load(m_readName);
	return nullptr;
}

inline void CEqAccessDetector::EndWrite() const
{
	// a write that conflicted with another one did not begin
	if (Atomic::Load(m_writeThreadId) != static_cast<uint64>(GetCurrentThreadID()))
		return;

	if (--m_writeDepth == 0)
		Atomic::Exchange(m_writeThreadId, static_cast<uint64>(0));
}

}

#define _MT_ACCESS_VAR_(line)	_mtAccess##line
#define _MT_ACCESS_VAR(line)	_MT_ACCESS_VAR_(line)

#define MT_ACCESS_DETECTOR(name) \
	Threading::CEqAccessDetector name

#define MT_READ(detector) \
	Threading::CEqScopedReadAccess _MT_ACCESS_VAR(__LINE__)(detector, __func__); \
	ASSERT_MSG(_MT_ACCESS_VAR(__LINE__).GetConflict() == nullptr, "Data race: %s reads " #detector " while another thread writes it in %s", __func__, _MT_ACCESS_VAR(__LINE__).GetConflict())

#define MT_WRITE(detector) \
	Threading::CEqScopedWriteAccess _MT_ACCESS_VAR(__LINE__)(detector, __func__); \
	ASSERT_MSG(_MT_ACCESS_VAR(__LINE__).GetConflict() == nullptr, "Data race: %s writes " #detector " while it is used in %s", __func__, _MT_ACCESS_VAR(__LINE__).GetConflict())

#else

#define MT_ACCESS_DETECTOR(name)	static_assert(true, "")
#define MT_READ(detector)			_SEMICOLON_REQ({})
#define MT_WRITE(detector)			_SEMICOLON_REQ({})

#endif // USE_ASSERTS

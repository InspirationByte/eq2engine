#include <gtest/gtest.h>

#include "core/core_common.h"

#ifdef USE_ASSERTS

using namespace Threading;

// calls the function in another thread
template<typename F>
static void CallInThread(F func)
{
	class CTestThread : public CEqThread
	{
	public:
		CTestThread(F& func) : m_func(func) {}
		int Run() override { m_func(); return 0; }
		F& m_func;
	};

	CTestThread thread(func);
	thread.StartThread("AccessTest");
	thread.StopThread();
}

TEST(ACCESS_DETECTOR_TESTS, NestedInOneThread)
{
	CEqAccessDetector access;
	CEqScopedWriteAccess write(access, "write");
	CEqScopedWriteAccess nestedWrite(access, "nestedWrite");
	CEqScopedReadAccess nestedRead(access, "nestedRead");

	EXPECT_EQ(write.GetConflict(), nullptr);
	EXPECT_EQ(nestedWrite.GetConflict(), nullptr);
	EXPECT_EQ(nestedRead.GetConflict(), nullptr);
}

TEST(ACCESS_DETECTOR_TESTS, WriteInsideOfRead)
{
	CEqAccessDetector access;
	CEqScopedReadAccess read(access, "read");
	CEqScopedWriteAccess write(access, "write");

	EXPECT_EQ(read.GetConflict(), nullptr);
	EXPECT_STREQ(write.GetConflict(), "read");
}

TEST(ACCESS_DETECTOR_TESTS, ReadersDoNotConflict)
{
	CEqAccessDetector access;
	CEqScopedReadAccess read(access, "read");
	CallInThread([&]() {
		CEqScopedReadAccess otherRead(access, "otherRead");
		EXPECT_EQ(otherRead.GetConflict(), nullptr);
	});
}

TEST(ACCESS_DETECTOR_TESTS, ConflictsWithWriteOfOtherThread)
{
	CEqAccessDetector access;
	{
		CEqScopedWriteAccess write(access, "write");
		CallInThread([&]() {
			CEqScopedReadAccess otherRead(access, "otherRead");
			CEqScopedWriteAccess otherWrite(access, "otherWrite");
			EXPECT_STREQ(otherRead.GetConflict(), "write");
			EXPECT_STREQ(otherWrite.GetConflict(), "write");
		});

		// the failed write of the other thread did not take over the access
		CEqScopedWriteAccess nestedWrite(access, "nestedWrite");
		EXPECT_EQ(nestedWrite.GetConflict(), nullptr);
	}

	CallInThread([&]() {
		CEqScopedWriteAccess otherWrite(access, "otherWrite");
		EXPECT_EQ(otherWrite.GetConflict(), nullptr);
	});
}

TEST(ACCESS_DETECTOR_TESTS, WriteConflictsWithReadOfOtherThread)
{
	CEqAccessDetector access;
	CEqScopedReadAccess read(access, "read");
	CallInThread([&]() {
		CEqScopedWriteAccess otherWrite(access, "otherWrite");
		EXPECT_STREQ(otherWrite.GetConflict(), "read");
	});
}

#endif // USE_ASSERTS

#include <gtest/gtest.h>

#include "core/core_common.h"
#include "tests_common.h"

// physics debug drawing is disabled in tests
class IDebugOverlay;
IDebugOverlay* debugoverlay = nullptr;

int main(int argc, char** argv)
{
	TestAppWrapper test(true, "physics_tests", argc, argv);
	testing::InitGoogleTest(&argc, argv);

	return RUN_ALL_TESTS();
}

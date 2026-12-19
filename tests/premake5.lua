group "Components"

project "testsCommonLib"
    kind "StaticLib"
	properties { "unitybuild" }
	uses {
		"coreLib", "frameworkLib", "e2Core",
		"gtest"
	}
    files {
		"tests_common.cpp",
		"tests_common.h"
	}
	
usage "testsCommonLib"
	links "testsCommonLib"
	includedirs { "./" }
	
----------------------------------------------------------

group ""

project "ds_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib", 
		"e2Core", 
		"testsCommonLib",
		"gtest"
	}
    files {
		"ds/*.cpp",
		"ds/*.h"
	}

project "math_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib",
		"e2Core",
		"testsCommonLib",
		"gtest"
	}
    files {
		"math/*.cpp",
		"math/*.h"
	}

project "ppmem_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib",
		"e2Core",
		"testsCommonLib",
		"gtest"
	}
    files {
		"ppmem/*.cpp",
		"ppmem/*.h"
	}

project "scripting_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib", 
		"e2Core", "testsCommonLib", "scriptLib",
		"public", "shared",
		"gtest", "lua"
	}
    files {		
		"scripting/*.cpp",
		"scripting/*.h"
	}

project "network_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib",
		"e2Core", "testsCommonLib", "networkLib", "blinkLib",
		"public", "shared",
		"gtest"
	}
    files {
		"network/*.cpp",
		"network/*.h"
	}
	filter "system:Windows"
		links { "wsock32" }

project "physics_tests"
    kind "ConsoleApp"
	properties { "unitybuild" }
    uses {
		"corelib", "frameworkLib",
		"e2Core", "testsCommonLib",
		"public", "shared",
		"physicsLib", "bullet2",
		"gtest"
	}
    files {
		"physics/*.cpp",
		"physics/*.h"
	}

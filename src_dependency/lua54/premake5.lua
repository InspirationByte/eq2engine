project "lua"
	kind "StaticLib"
	language "C"
	properties	{ "thirdpartylib" }
	files {
		"./src/*.c"
	}
	
	removefiles {
		"./src/lua.c",
	}
	
	defines { "LUA_COMPAT_MODULE" } 

	-- Lua errors are C++ exceptions then: longjmp skips the destructors of the native functions.
	-- MSVC doesn't need it, its longjmp unwinds the stack
	filter "system:linux"
		compileas "C++"
	filter {}

usage "lua"
	includedirs {
		"./src",
	}

	links { "lua" }


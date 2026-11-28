--
-- Name:        vscode_project.lua
-- Purpose:     Generate a vscode C/C++ project file.
-- Author:      Ryan Pusztai
-- Modified by: Andrea Zanellato
--              Manu Evans
--              Tom van Dijck
--              Yehonatan Ballas
--              Jan "GamesTrap" Schürkamp
-- Created:     2013/05/06
-- Updated:     2022/12/29
-- Copyright:   (c) 2008-2020 Yehonatan Ballas, Jason Perkins and the Premake project
--              (c) 2022-2023 Jan "GamesTrap" Schürkamp
--

local p = premake
local tree = p.tree
local project = p.project
local config = p.config
local vscode = p.modules.vscode

vscode.project = {}
local m = vscode.project

function m.getcompiler(cfg)
	local toolset = p.tools[_OPTIONS.cc or cfg.toolset or p.CLANG]
	if not toolset then
		error("Invalid toolset '" + (_OPTIONS.cc or cfg.toolset) + "'")
	end
	return toolset
end

function m.getcorecount()
	local cores = 0

	if os.host() == "windows" then
		local result, errorcode = os.outputof("wmic cpu get NumberOfCores")
		for core in result:gmatch("%d+") do
			cores = cores + core
		end
	elseif os.host() == "linux" then
		local result, errorcode = os.outputof("nproc")
		cores = result
	end

	cores = math.ceil(cores * 0.75)

	if cores <= 0 then
		cores = 1
	end

	return cores
end

local function isRunnableConfig(cfg)
	return cfg.kind == "ConsoleApp" or cfg.kind == "WindowedApp"
end

-- Splits a configuration name 'Configuration|Platform' into its parts
local function solutionConfigParts(cfg)
	local configName, platform = cfg.name:match("^(.-)%|(.*)$")
	if configName == nil then
		return cfg.name, nil
	end
	return configName, platform
end

local function makeConfigName(cfg)
	return string.lower(cfg.name):gsub("%|", "_")
end

local function solutionPath(scope, name)
	local slnLocation = ''
	if scope.vscode_solution ~= nil then
		slnLocation = '/'..scope.vscode_solution
	end
	return string.format('${workspaceRoot}%s/%s.sln', slnLocation, name)
end

local function buildTaskString(label, linuxCommand, windowsArgs, isDefault)
	local output = ''
	output = output .. '\t\t{\n'
	output = output .. string.format('\t\t\t"label": "%s",\n', label)
	output = output .. '\t\t\t"type": "shell",\n'
	output = output .. '\t\t\t"linux":\n'
	output = output .. '\t\t\t{\n'
	output = output .. string.format('\t\t\t\t"command": "%s",\n', linuxCommand)
	output = output .. '\t\t\t\t"problemMatcher": "$gcc",\n'
	output = output .. '\t\t\t},\n'
	output = output .. '\t\t\t"windows":\n'
	output = output .. '\t\t\t{\n'
	output = output .. '\t\t\t\t"command": "cls && msbuild",\n'
	output = output .. '\t\t\t\t"args":\n'
	output = output .. '\t\t\t\t[\n'
	for _, arg in ipairs(windowsArgs) do
		output = output .. string.format('\t\t\t\t\t"%s",\n', arg)
	end
	output = output .. '\t\t\t\t],\n'
	output = output .. '\t\t\t\t"problemMatcher": "$msCompile",\n'
	output = output .. '\t\t\t},\n'
	output = output .. '\t\t\t"group":\n'
	output = output .. '\t\t\t{\n'
	output = output .. '\t\t\t\t"kind": "build",\n'
	if isDefault then
		output = output .. '\t\t\t\t"isDefault": true,\n'
	end
	output = output .. '\t\t\t},\n'
	output = output .. '\t\t},\n'
	return output
end

-- Generates the whole tasks.json: a 'Build All' task per configuration and one
-- 'Build <app> & deps' task per runnable project. Application build targets include their
-- dependencies: make target dependencies on Linux, MSBuild project references on Windows.
function m.vscode_tasks(wks, tasksFile)
	local output = ""
	local first = true

	for cfg in p.workspace.eachconfig(wks) do
		local configName, platform = solutionConfigParts(cfg)
		local windowsArgs = {
			string.format('/m:%s', m.getcorecount()),
			solutionPath(wks, wks.name),
			string.format('/p:Configuration=%s', configName),
		}
		if platform ~= nil then
			table.insert(windowsArgs, string.format('/p:Platform=%s', platform))
		end

		output = output .. buildTaskString(
			string.format('Build All (%s)', cfg.name),
			string.format('clear && time make config=%s -j%s', makeConfigName(cfg), m.getcorecount()),
			windowsArgs,
			first)
		first = false
	end

	for prj in p.workspace.eachproject(wks) do
		if project.isc(prj) or project.iscpp(prj) then
			for cfg in project.eachconfig(prj) do
				if isRunnableConfig(cfg) then
					local configName, platform = solutionConfigParts(cfg)
					local windowsArgs = {
						string.format('/m:%s', m.getcorecount()),
						solutionPath(prj, wks.name),
						string.format('/p:Configuration=%s', configName),
					}
					if platform ~= nil then
						table.insert(windowsArgs, string.format('/p:Platform=%s', platform))
					end
					table.insert(windowsArgs, string.format('/t:%s', prj.name))

					output = output .. buildTaskString(
						string.format('Build %s & deps (%s)', prj.name, cfg.name),
						string.format('clear && time make config=%s %s -j%s', makeConfigName(cfg), prj.name, m.getcorecount()),
						windowsArgs,
						false)
				end
			end
		end
	end

	tasksFile:write(output)
end

function m.vscode_launch(prj, launchFile)
	local output = ""

	for cfg in project.eachconfig(prj) do
		if cfg.kind == "ConsoleApp" or cfg.kind == "WindowedApp" then --Ignore non executable configuration(s) in launch.json
			local buildName = "Build " .. prj.name .. " (" .. cfg.name .. ")"
			local target = path.getrelative(prj.workspace.location, prj.location)
			local gdbPath = ""
			if os.host() == "linux" then
				gdbPath = os.outputof("which gdb")
			end
			local programPath = path.getrelative(prj.workspace.location, cfg.buildtarget.abspath)

			output = output .. '\t\t{\n'
			output = output .. string.format('\t\t\t"name": "Run %s (%s)",\n', prj.name, cfg.name)
			output = output .. '\t\t\t"request": "launch",\n'
			output = output .. '\t\t\t"type": "cppdbg",\n'
			output = output .. string.format('\t\t\t"program": "${workspaceRoot}/%s",\n', programPath)
			output = output .. '\t\t\t"linux":\n'
			output = output .. '\t\t\t{\n'
			output = output .. string.format('\t\t\t\t"name": "Run %s (%s)",\n', prj.name, cfg.name)
			output = output .. '\t\t\t\t"type": "cppdbg",\n'
			output = output .. '\t\t\t\t"request": "launch",\n'
			output = output .. string.format('\t\t\t\t"program": "${workspaceRoot}/%s",\n', programPath)
			output = output .. '\t\t\t\t"externalConsole": false,\n'
			output = output .. string.format('\t\t\t\t"miDebuggerPath": "%s",\n', gdbPath)
			output = output .. '\t\t\t\t"MIMode": "gdb",\n'
			output = output .. '\t\t\t\t"setupCommands":\n'
			output = output .. '\t\t\t\t[\n'
			output = output .. '\t\t\t\t\t{\n'
			output = output .. '\t\t\t\t\t\t"text": "-enable-pretty-printing",\n'
			output = output .. '\t\t\t\t\t\t"description": "enable pretty printing",\n'
			output = output .. '\t\t\t\t\t\t"ignoreFailures": true,\n'
			output = output .. '\t\t\t\t\t},\n'
			output = output .. '\t\t\t\t],\n'
			output = output .. '\t\t\t},\n'
			output = output .. '\t\t\t"windows":\n'
			output = output .. '\t\t\t{\n'
			output = output .. string.format('\t\t\t\t"name": "Run %s (%s)",\n', prj.name, cfg.name)
			output = output .. '\t\t\t\t"console": "externalTerminal",\n'
			output = output .. '\t\t\t\t"type": "cppvsdbg",\n'
			output = output .. '\t\t\t\t"request": "launch",\n'
			output = output .. string.format('\t\t\t\t"program": "${workspaceRoot}/%s",\n', programPath)
			output = output .. '\t\t\t},\n'
			output = output .. '\t\t\t"stopAtEntry": false,\n'
			output = output .. '\t\t\t"cwd": "'..(cfg.vscode_launch_cwd or string.format('${workspaceRoot}/%s', target))..'",\n'
			if prj.vscode_launch_visualizerFile ~= nil then
				output = output .. '\t\t\t"visualizerFile": "'..prj.vscode_launch_visualizerFile..'",\n'
				output = output .. '\t\t\t"showDisplayString": true,\n'
			end
			if prj.vscode_launch_args ~= nil then
				output = output .. '\t\t\t"args":[\n'
				for i,v in ipairs(prj.vscode_launch_args) do
					output = output .. '\t\t\t\t"'..v..'",\n'
				end
				output = output .. '\t\t\t],\n'
			end
			if cfg.vscode_launch_environment ~= nil then
				output = output .. '\t\t\t"environment":[\n'
				for k,v in pairs(cfg.vscode_launch_environment) do
					output = output .. '\t\t\t\t{\n'
					output = output .. '\t\t\t\t\t"name": "'..k..'",\n'
					output = output .. '\t\t\t\t\t"value": "'..v..'"\n'
					output = output .. '\t\t\t\t},\n'
				end
				output = output .. '\t\t\t],\n'
			end
			output = output .. string.format('\t\t\t"preLaunchTask": "Build %s & deps (%s)",\n', prj.name, cfg.name)
			output = output .. '\t\t},\n'
		end
	end

	launchFile:write(output)
end

function m.vscode_c_cpp_properties(prj, propsFile)
	local cdialect = "${default}"
	if prj.cdialect then
		cdialect = string.lower(prj.cdialect)
	end

	local cppdialect = "${default}"
	if prj.cppdialect then
		cppdialect = string.lower(prj.cppdialect)
	end

	local output = ""

	for cfg in project.eachconfig(prj) do
		output = output .. '\t\t{\n'
		output = output .. string.format('\t\t\t"name": "%s (%s)",\n', prj.name, cfg.name)
		output = output .. '\t\t\t"includePath":\n'
		output = output .. '\t\t\t[\n'
		output = output .. '\t\t\t\t"${workspaceFolder}/**"'
		if #cfg.includedirs > 0 or #cfg.externalincludedirs > 0 then
			output = output .. ','
		end
		output = output .. '\n'
		for _, includedir in ipairs(cfg.includedirs) do
			output = output .. string.format('\t\t\t\t"%s",\n', includedir)
		end
		for _, includedir in ipairs(cfg.externalincludedirs) do
			output = output .. string.format('\t\t\t\t"%s",\n', includedir)
		end
		if #cfg.includedirs > 0 or #cfg.externalincludedirs > 0 then
			output = output:sub(1, -3) .. '\n'
		end
		output = output .. '\t\t\t],\n'
		output = output .. '\t\t\t"defines":\n'
		output = output .. '\t\t\t[\n'
		for i = 1, #cfg.defines do
			output = output .. string.format('\t\t\t\t"%s",\n', cfg.defines[i]:gsub('"','\\"'))
		end
		if #cfg.defines > 0 then
			output = output:sub(1, -3) .. '\n'
		end
		output = output .. '\t\t\t],\n'
		output = output .. string.format('\t\t\t"cStandard": "%s",\n', cdialect)
		output = output .. string.format('\t\t\t"cppStandard": "%s",\n', cppdialect)
		output = output .. '\t\t\t"intelliSenseMode": "${default}"\n'

		output = output .. '\t\t},\n'
	end

	propsFile:write(output)
end

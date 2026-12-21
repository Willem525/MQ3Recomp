package main

import (
	"context"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"time"

	"golang.org/x/sys/windows/registry"
)

type visualStudio struct {
	InstallationPath    string
	InstallationVersion string
}

func filesExist(root string, names ...string) bool {
	for _, name := range names {
		info, err := os.Stat(filepath.Join(root, name))
		if err != nil || !info.Mode().IsRegular() {
			return false
		}
	}
	return true
}

func (vs visualStudio) generator() string {
	switch strings.SplitN(vs.InstallationVersion, ".", 2)[0] {
	case "18":
		return "Visual Studio 18 2026"
	case "17":
		return "Visual Studio 17 2022"
	case "16":
		return "Visual Studio 16 2019"
	}
	return ""
}

func detectVisualStudio() visualStudio {
	programFiles := os.Getenv("ProgramFiles(x86)")
	if programFiles == "" {
		return visualStudio{}
	}
	vswhere := filepath.Join(programFiles, "Microsoft Visual Studio", "Installer", "vswhere.exe")
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	probe := exec.CommandContext(ctx, vswhere, "-latest", "-products", "*", "-version", "[16.0,19.0)", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-format", "json", "-utf8")
	probe.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	probe.WaitDelay = time.Second
	data, err := probe.Output()
	var found []visualStudio
	if err != nil || json.Unmarshal(data, &found) != nil || len(found) == 0 {
		return visualStudio{}
	}
	vs := found[0]
	if vs.generator() == "" || !filesExist(vs.InstallationPath, `MSBuild\Current\Bin\MSBuild.exe`) {
		return visualStudio{}
	}
	toolsets, _ := filepath.Glob(filepath.Join(vs.InstallationPath, "VC", "Tools", "MSVC", "*"))
	for _, toolset := range toolsets {
		if filesExist(toolset, `bin\Hostx64\x64\cl.exe`, `bin\Hostx64\x64\link.exe`, `include\vector`, `lib\x64\libcpmt.lib`) {
			return vs
		}
	}
	return visualStudio{}
}

func hasWindowsSDK() bool {
	root := filepath.Join(os.Getenv("ProgramFiles(x86)"), "Windows Kits", "10")
	if key, err := registry.OpenKey(registry.LOCAL_MACHINE, `SOFTWARE\Microsoft\Windows Kits\Installed Roots`, registry.QUERY_VALUE|registry.WOW64_32KEY); err == nil {
		if path, _, err := key.GetStringValue("KitsRoot10"); err == nil && filepath.IsAbs(path) {
			root = path
		}
		key.Close()
	}
	versions, _ := filepath.Glob(filepath.Join(root, "Include", "10.*"))
	for _, include := range versions {
		version := filepath.Base(include)
		if filesExist(include, `um\Windows.h`, `ucrt\stdio.h`) &&
			filesExist(filepath.Join(root, "Lib", version), `um\x64\kernel32.lib`, `ucrt\x64\ucrt.lib`) &&
			filesExist(filepath.Join(root, "bin", version, "x64"), "rc.exe", "mt.exe") {
			return true
		}
	}
	return false
}

func buildGenerator(vs visualStudio) []string {
	_, clErr := exec.LookPath("cl.exe")
	_, ninjaErr := exec.LookPath("ninja.exe")
	if os.Getenv("VSCMD_ARG_TGT_ARCH") == "x64" && clErr == nil && ninjaErr == nil {
		return []string{"-G", "Ninja", "-DCMAKE_CXX_COMPILER=cl.exe", "-DCMAKE_C_COMPILER=cl.exe"}
	}
	return []string{"-G", vs.generator(), "-A", "x64", "-DCMAKE_GENERATOR_INSTANCE=" + vs.InstallationPath}
}

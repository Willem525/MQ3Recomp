package main

import (
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

const runtimeWorkerFlag = "--mq3-runtime-worker"

func runtimeCommand(ctx context.Context, artifact string, args ...string) (*exec.Cmd, error) {
	artifact, err := filepath.Abs(artifact)
	if err != nil {
		return nil, err
	}
	executable := artifact
	if strings.EqualFold(filepath.Ext(artifact), ".dll") {
		executable, err = os.Executable()
		if err != nil {
			return nil, err
		}
		args = append([]string{runtimeWorkerFlag, artifact}, args...)
	}
	cmd := exec.CommandContext(ctx, executable, args...)
	cmd.Env = append(cmd.Environ(), "MQ3_LAUNCHER_LANGUAGE="+launcherLanguage)
	cmd.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	return cmd, nil
}

func runWorker(artifact string, args []string) (int, error) {
	name := filepath.Base(artifact)
	_, _, versioned := parseRuntimeName(name)
	if !filepath.IsAbs(artifact) || !strings.EqualFold(filepath.Ext(artifact), ".dll") ||
		(!versioned && name != "mq3_boot_window.dll") {
		return 1, errors.New(tr("módulo de jogo inválido"))
	}
	handle, err := windows.LoadLibraryEx(artifact, 0, windows.LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|windows.LOAD_LIBRARY_SEARCH_SYSTEM32)
	if err != nil {
		return 1, fmt.Errorf(tr("carregar módulo do jogo: %w"), err)
	}
	defer windows.FreeLibrary(handle)
	address, err := windows.GetProcAddress(handle, "mq3_runtime_main")
	if err != nil {
		return 1, fmt.Errorf(tr("localizar entrada do jogo: %w"), err)
	}
	argv := make([]*byte, len(args)+2)
	for i, arg := range append([]string{artifact}, args...) {
		argv[i], err = syscall.BytePtrFromString(arg)
		if err != nil {
			return 1, err
		}
	}
	code, _, _ := syscall.SyscallN(address, uintptr(len(args)+1), uintptr(unsafe.Pointer(&argv[0])))
	runtime.KeepAlive(argv)
	return int(int32(code)), nil
}

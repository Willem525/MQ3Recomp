package main

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"testing"
)

func TestDistributionOrder(t *testing.T) {
	cases := []struct {
		candidate, current string
		newer              bool
	}{
		{"v0.1.0-rc", "0.1.0-rc", false},
		{"v0.1.0-rc.1", "0.1.0-rc", true},
		{"v0.1.0", "0.1.0-rc.9", true},
		{"v0.1.0-rc.9", "0.1.0", false},
		{"v0.1.1", "0.1.0", true},
		{"not-a-version", "0.1.0", false},
	}
	for _, c := range cases {
		if got := newerDistribution(c.candidate, c.current); got != c.newer {
			t.Errorf("newerDistribution(%q, %q) = %t, want %t", c.candidate, c.current, got, c.newer)
		}
	}
}

func TestSelectUpdateRequiresMatchingAssetAndDigest(t *testing.T) {
	goodDigest := "sha256:" + hex.EncodeToString(make([]byte, 32))
	data := []byte(`[
		{"tag_name":"v0.1.0-rc.2","assets":[{"name":"other.exe","digest":"` + goodDigest + `","size":10}]},
		{"tag_name":"v0.1.0-rc.1","assets":[{"name":"mq3r-v0.1.0-rc.1.exe","digest":"` + goodDigest + `","size":10}]},
		{"tag_name":"v0.1.0-rc.3","draft":true,"assets":[{"name":"mq3r-v0.1.0-rc.3.exe","digest":"` + goodDigest + `","size":10}]}
	]`)
	release, asset, err := selectUpdate(data, "0.1.0-rc")
	if err != nil || release == nil || asset == nil || release.TagName != "v0.1.0-rc.1" {
		t.Fatalf("unexpected update selection: release=%+v asset=%+v err=%v", release, asset, err)
	}
}

func TestVerifyDownloadedFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), "synthetic.exe")
	content := []byte("synthetic test executable")
	if err := os.WriteFile(path, content, 0600); err != nil {
		t.Fatal(err)
	}
	digest := sha256.Sum256(content)
	asset := updateAsset{Name: "synthetic.exe", Size: int64(len(content)), Digest: "sha256:" + hex.EncodeToString(digest[:])}
	if err := verifyFile(path, asset); err != nil {
		t.Fatal(err)
	}
	asset.Size++
	if err := verifyFile(path, asset); err == nil {
		t.Fatal("modified release size accepted")
	}
}

func TestReplaceExecutableKeepsRecoveryCopy(t *testing.T) {
	dir := t.TempDir()
	target := filepath.Join(dir, "launcher.exe")
	staged := filepath.Join(dir, "update.exe")
	oldContent := []byte("old synthetic launcher")
	newContent := []byte("new synthetic launcher")
	for path, content := range map[string][]byte{target: oldContent, staged: newContent} {
		if err := os.WriteFile(path, content, 0600); err != nil {
			t.Fatal(err)
		}
	}
	digest := sha256.Sum256(newContent)
	backup, err := replaceExecutable(target, staged, "sha256:"+hex.EncodeToString(digest[:]))
	if err != nil {
		t.Fatal(err)
	}
	for path, want := range map[string]string{target: string(newContent), backup: string(oldContent)} {
		got, err := os.ReadFile(path)
		if err != nil || string(got) != want {
			t.Fatalf("%s = %q, %v; want %q", path, got, err, want)
		}
	}
}

func TestMissingParentAlreadyExited(t *testing.T) {
	if err := waitForExit(999999); err != nil {
		t.Fatal(err)
	}
}

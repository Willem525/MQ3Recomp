package main

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strconv"
	"testing"
)

func TestPublicReleaseDownload(t *testing.T) {
	content := []byte("synthetic launcher update")
	digest := sha256.Sum256(content)
	asset := updateAsset{Name: "mq3r-v0.1.0.exe", Size: int64(len(content)),
		Digest: "sha256:" + hex.EncodeToString(digest[:])}
	server := httptest.NewServer(http.HandlerFunc(func(writer http.ResponseWriter, request *http.Request) {
		switch request.URL.Path {
		case "/releases":
			if request.Header.Get("Accept") != "application/vnd.github+json" {
				t.Errorf("missing GitHub API accept header")
			}
			writer.Write([]byte(`[{"tag_name":"v0.1.0","assets":[{"name":"mq3r-v0.1.0.exe","digest":"` +
				asset.Digest + `","size":` + strconv.Itoa(len(content)) + `}]}]`))
		case "/asset":
			writer.Write(content)
		default:
			http.NotFound(writer, request)
		}
	}))
	defer server.Close()
	data, err := releaseList(context.Background(), server.Client(), server.URL+"/releases")
	if err != nil {
		t.Fatal(err)
	}
	release, selected, err := selectUpdate(data, "0.1.0-rc")
	if err != nil || release == nil || selected == nil || release.TagName != "v0.1.0" {
		t.Fatalf("public stable update not selected: release=%+v asset=%+v err=%v", release, selected, err)
	}
	url, err := releaseDownloadURL(*release, *selected)
	if err != nil || url != "https://github.com/Willem525/MQ3Recomp/releases/download/v0.1.0/mq3r-v0.1.0.exe" {
		t.Fatalf("unexpected download URL: %s, %v", url, err)
	}
	path := filepath.Join(t.TempDir(), selected.Name)
	if err := downloadRelease(context.Background(), server.Client(), server.URL+"/asset", path, *selected); err != nil {
		t.Fatal(err)
	}
	got, err := os.ReadFile(path)
	if err != nil || string(got) != string(content) {
		t.Fatalf("downloaded content = %q, %v", got, err)
	}
}

func TestPublicDownloadRejectsWrongDigest(t *testing.T) {
	content := []byte("synthetic launcher update")
	server := httptest.NewServer(http.HandlerFunc(func(writer http.ResponseWriter, _ *http.Request) {
		writer.Write(content)
	}))
	defer server.Close()
	path := filepath.Join(t.TempDir(), "update.exe")
	asset := updateAsset{Size: int64(len(content)), Digest: "sha256:" + hex.EncodeToString(make([]byte, 32))}
	if err := downloadRelease(context.Background(), server.Client(), server.URL, path, asset); err == nil {
		t.Fatal("invalid download digest accepted")
	}
	if _, err := os.Stat(path); !os.IsNotExist(err) {
		t.Fatalf("invalid download remained on disk: %v", err)
	}
}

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

func TestInstalledVersionsFindInstaller013(t *testing.T) {
	digest := "sha256:" + hex.EncodeToString(make([]byte, 32))
	data := []byte(`[{"tag_name":"v0.1.3","assets":[{"name":"mq3r-v0.1.3.exe","digest":"` +
		digest + `","size":123}]}]`)
	for _, current := range []string{"0.1.1", "0.1.2"} {
		release, asset, err := selectUpdate(data, current)
		if err != nil || release == nil || asset == nil || release.TagName != "v0.1.3" {
			t.Fatalf("%s did not find installer: release=%+v asset=%+v err=%v", current, release, asset, err)
		}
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

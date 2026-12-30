// SPDX-License-Identifier: GPL-2.0-only
// Host unit tests for Switch 2 BraveStore core logic:
// glob matching, golden protection guards, SHA256SUMS parsing, GitHub JSON parsing,
// atomic direct_nro install + NRO0 validation + rollback, zip_extract with standin.nso
// protection, and kaihen_pkg (standard, nx2-fork overlay, and okaihen bin-root layouts).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../source/config.h"
#include "../source/github.h"
#include "../source/installer.h"
#include "../source/util.h"

#define ASSERT_MSG(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        exit(1); \
    } \
} while (0)

static void writeRawFile(const char* path, const void* data, size_t len) {
    ASSERT_MSG(makeParents(path), "makeParents failed");
    FILE* fp = fopen(path, "wb");
    ASSERT_MSG(fp != NULL, "fopen failed");
    ASSERT_MSG(fwrite(data, 1, len, fp) == len, "fwrite failed");
    fclose(fp);
}

static void makeFakeNro(const char* path, const char* payload) {
    unsigned char buf[128];
    memset(buf, 0, sizeof(buf));
    memcpy(buf + 0x10, "NRO0", 4);
    snprintf((char*)(buf + 0x20), sizeof(buf) - 0x20, "%s", payload);
    writeRawFile(path, buf, sizeof(buf));
}

static void testGlobAndProtection(void) {
    ASSERT_MSG(globMatch("nx2-flow-*.zip", "nx2-flow-0.9.2.zip"), "glob star");
    ASSERT_MSG(!globMatch("nx2-flow-*.zip", "nxflow-0.9.2-switch1.zip"), "glob non-match");
    ASSERT_MSG(globMatch("N-Launcher-*-Switch2.zip", "N-Launcher-v0.0.52-Switch2.zip"), "glob n-launcher");
    ASSERT_MSG(globMatch("*.NRO", "seedswap.nro"), "glob case insensitive");

    ASSERT_MSG(isHardProtectedSavePath("kanso/0100/save/data.bin"), "protect kanso save");
    ASSERT_MSG(isHardProtectedSavePath("nx2-flow/0400/lfs-save/slot0"), "protect nx2-flow lfs-save");
    ASSERT_MSG(isHardProtectedSavePath("nx2/.donor-saves/foo"), "protect donor saves");
    ASSERT_MSG(isHardProtectedSavePath("switch/nx2-brerun/contents/0100/saves/a.sav"), "protect brerun saves");
    ASSERT_MSG(!isHardProtectedSavePath("switch/nx2-flow/nx2-flow.nro"), "allow normal nro");

    ASSERT_MSG(isProtectedUserConfig("nx2-flow/game.cfg"), "protect game.cfg");
    ASSERT_MSG(isProtectedUserConfig("switch/prod.keys"), "protect prod.keys");
    ASSERT_MSG(!isProtectedUserConfig("switch/nx2-flow/licenses.txt"), "allow licenses.txt");

    ASSERT_MSG(!isSafeRelPath("../etc/passwd"), "reject traversal");
    ASSERT_MSG(!isSafeRelPath("/abs/path"), "reject abs");
    ASSERT_MSG(isSafeRelPath("switch/nx2-flow/nx2-flow.nro"), "accept safe rel");

    ASSERT_MSG(compareVersionTags("v0.9.2", "v0.9.1") > 0, "semver compare");
    ASSERT_MSG(compareVersionTags("20261219.1", "20261208.1") > 0, "date compare");
    ASSERT_MSG(compareVersionTags("1.0.0", "20261219.1") > 0, "semver > date");
    printf("[PASS] glob, protection guards, path safety, version compare\n");
}

static void testSha256SumsAndGithubJson(void) {
    const char* sums =
        "000e63958caf49a540c8ed40e41d0ed5618a52eb159a1eb67b91b9d4c11d48c5  N-Launcher-v0.0.52-Switch2.zip\n"
        "a46234a77247008427859a690aa340d076ff5e9e7df9c7d5bf870151d20b0b44 *./n-launcher.nro\n";
    char hex[65];
    ASSERT_MSG(githubParseSha256Sums(sums, "N-Launcher-v0.0.52-Switch2.zip", hex), "parse sum 1");
    ASSERT_MSG(strcmp(hex, "000e63958caf49a540c8ed40e41d0ed5618a52eb159a1eb67b91b9d4c11d48c5") == 0, "sum 1 match");
    ASSERT_MSG(githubParseSha256Sums(sums, "n-launcher.nro", hex), "parse sum 2");
    ASSERT_MSG(strcmp(hex, "a46234a77247008427859a690aa340d076ff5e9e7df9c7d5bf870151d20b0b44") == 0, "sum 2 match");

    const char* rel_json =
        "[{\"tag_name\":\"v0.9.2\",\"name\":\"nx2-flow 0.9.2\",\"prerelease\":true,\"draft\":false,"
        "\"published_at\":\"2026-12-20T00:00:00Z\",\"body\":\"- Fix standin\\r\\n- Better UI\","
        "\"assets\":["
        "{\"name\":\"nx2-flow-0.9.2.zip\",\"size\":15527380,\"digest\":\"sha256:e46e1a1ede3a7496387f832eb685afc454c04f429b1a1df62e3759b7e9946ddd\","
        "\"browser_download_url\":\"https://example.invalid/nx2-flow-0.9.2.zip\"}]}]";

    RepoConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    strcpy(cfg.asset_pattern, "nx2-flow-*.zip");
    cfg.include_prereleases = false;
    RemoteState rem;
    ASSERT_MSG(!githubParseReleasesJson(rel_json, &cfg, &rem), "skip prerelease when disabled");
    cfg.include_prereleases = true;
    ASSERT_MSG(githubParseReleasesJson(rel_json, &cfg, &rem), "accept prerelease when enabled");
    ASSERT_MSG(strcmp(rem.tag, "v0.9.2") == 0, "parsed tag");
    ASSERT_MSG(strcmp(rem.asset_name, "nx2-flow-0.9.2.zip") == 0, "parsed asset");
    ASSERT_MSG(strcmp(rem.asset_sha256, "e46e1a1ede3a7496387f832eb685afc454c04f429b1a1df62e3759b7e9946ddd") == 0, "parsed digest");
    printf("[PASS] SHA256SUMS and GitHub Releases JSON parser\n");
}

static void testDirectNroAndRollback(StoreState* store) {
    int idx = storeFindById(store, "seedswap");
    ASSERT_MSG(idx >= 0, "seedswap default repo exists");

    // Pre-seed old seedswap.nro
    char dst[PATH_BUF_SIZE];
    makeSdPath(dst, sizeof(dst), "switch/seedswap.nro");
    makeFakeNro(dst, "OLD_V1");

    // Bad NRO (no NRO0 magic) must be rejected and old file untouched!
    char bad_file[PATH_BUF_SIZE];
    snprintf(bad_file, sizeof(bad_file), "%s/bad.nro", WORK_DIR);
    writeRawFile(bad_file, "NOT_AN_NRO_HEADER_AT_ALL_0123456789", 35);
    InstallOutcome out;
    ASSERT_MSG(!installerInstallLocalFile(store, (unsigned)idx, bad_file, "v1.13.0",
                                          "seedswap.nro", "", NULL, NULL, NULL, &out),
               "reject bad NRO");

    // Valid NRO with verified SHA-256
    char good_file[PATH_BUF_SIZE];
    snprintf(good_file, sizeof(good_file), "%s/good.nro", WORK_DIR);
    makeFakeNro(good_file, "NEW_V2");
    char expected_sha[65];
    ASSERT_MSG(brewSha256FileHex(good_file, expected_sha, NULL), "hash good nro");

    ASSERT_MSG(installerInstallLocalFile(store, (unsigned)idx, good_file, "v1.13.0",
                                         "seedswap.nro", expected_sha, NULL, NULL, NULL, &out),
               "install valid NRO");
    ASSERT_MSG(out.sha256_verified, "sha256 verified flag");
    ASSERT_MSG(store->items[idx].inst.has_backup, "backup recorded");

    char* after = readFileText(dst, 256, NULL);
    ASSERT_MSG(after && memcmp(after + 0x20, "NEW_V2", 6) == 0, "new file installed");
    free(after);

    // Rollback to OLD_V1
    ASSERT_MSG(installerRollbackRepo(store, (unsigned)idx, NULL, NULL, NULL, &out), "rollback NRO");
    after = readFileText(dst, 256, NULL);
    ASSERT_MSG(after && memcmp(after + 0x20, "OLD_V1", 6) == 0, "rolled back to old file");
    free(after);
    printf("[PASS] direct_nro atomic install, NRO0/SHA-256 validation, and .bak rollback\n");
}

static void testZipProtectedAndKaihenLayouts(StoreState* store) {
    // 1. Pre-seed patched standin.nso (59573 B marker) and save file + game.cfg
    char standin[PATH_BUF_SIZE], savef[PATH_BUF_SIZE], cfgf[PATH_BUF_SIZE];
    makeSdPath(standin, sizeof(standin), "nx2-flow/standin.nso");
    makeSdPath(savef, sizeof(savef), "nx2-flow/0400/save/progress.dat");
    makeSdPath(cfgf, sizeof(cfgf), "nx2-flow/game.cfg");
    writeRawFile(standin, "PATCHED_STANDIN_PR2", 19);
    writeRawFile(savef, "MY_PRECIOUS_SAVE", 16);
    writeRawFile(cfgf, "USER_CFG=1", 10);

    // Create a test nx2-flow zip via python3 helper in SD_ROOT/tmp_zips
    char zip_nx2[PATH_BUF_SIZE], zip_okaihen[PATH_BUF_SIZE];
    snprintf(zip_nx2, sizeof(zip_nx2), "%s/test_nx2.zip", WORK_DIR);
    snprintf(zip_okaihen, sizeof(zip_okaihen), "%s/test_okaihen.zip", WORK_DIR);
    makeParents(zip_nx2);

    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
        "python3 -c 'import zipfile\n"
        "nro = b\"\\x00\"*16 + b\"NRO0\" + b\"\\x00\"*44 + b\"NX2FLOW_NEW\"\n"
        "with zipfile.ZipFile(\"%s\", \"w\") as z:\n"
        "  z.writestr(\"switch/nx2-flow/nx2-flow.nro\", nro)\n"
        "  z.writestr(\"nx2-flow/standin.nso\", b\"STOCK_STANDIN\")\n"
        "  z.writestr(\"nx2-flow/0400/save/progress.dat\", b\"WIPED\")\n"
        "  z.writestr(\"nx2-flow/game.cfg\", b\"OVERWRITTEN\")\n"
        "with zipfile.ZipFile(\"%s\", \"w\") as z:\n"
        "  z.writestr(\"hen/main\", b\"OKAIHEN_HEN_NEW\")\n"
        "  z.writestr(\"ro/main\", b\"OKAIHEN_RO_NEW\")\n"
        "  z.writestr(\"attach/subsdk\", b\"SUBSDK\")\n"
        "  z.writestr(\"bootstrap.bin\", b\"BOOT\")\n"
        "  z.writestr(\"libkaihen/libkaihen.a\", b\"SDK_SKIP\")\n'",
        zip_nx2, zip_okaihen);
    ASSERT_MSG(system(cmd) == 0, "create test zips");

    // Test nx2-flow zip_extract with protection ON
    int nx2_idx = storeFindById(store, "nx2-flow");
    ASSERT_MSG(nx2_idx >= 0, "nx2-flow exists");
    InstallOutcome out;
    ASSERT_MSG(installerInstallLocalFile(store, (unsigned)nx2_idx, zip_nx2, "v0.9.2",
                                         "nx2-flow-0.9.2.zip", "", NULL, NULL, NULL, &out),
               "install nx2-flow zip");
    ASSERT_MSG(out.skipped_protected == 3, "skipped standin.nso + save + game.cfg");
    ASSERT_MSG(out.files_installed == 1, "only nx2-flow.nro installed");

    char* t1 = readFileText(standin, 64, NULL);
    char* t2 = readFileText(savef, 64, NULL);
    char* t3 = readFileText(cfgf, 64, NULL);
    ASSERT_MSG(t1 && strcmp(t1, "PATCHED_STANDIN_PR2") == 0, "patched standin.nso untouched!");
    ASSERT_MSG(t2 && strcmp(t2, "MY_PRECIOUS_SAVE") == 0, "save file untouched!");
    ASSERT_MSG(t3 && strcmp(t3, "USER_CFG=1") == 0, "user game.cfg untouched!");
    free(t1); free(t2); free(t3);

    // Pre-seed old /kaihen/bin/hen/main & system.json
    char old_hen[PATH_BUF_SIZE], sysj[PATH_BUF_SIZE];
    makeSdPath(old_hen, sizeof(old_hen), "kaihen/bin/hen/main");
    makeSdPath(sysj, sizeof(sysj), "kaihen/system.json");
    writeRawFile(old_hen, "OLD_HEN_BIN", 11);
    writeRawFile(sysj, "{\"version\":\"20261208.1\",\"hen_reload\":1}", 39);

    int ok_idx = storeFindById(store, "okaihen");
    ASSERT_MSG(ok_idx >= 0, "okaihen repo exists");
    ASSERT_MSG(installerInstallLocalFile(store, (unsigned)ok_idx, zip_okaihen, "build-test",
                                         "okaihen.zip", "", NULL, NULL, NULL, &out),
               "install okaihen bin-root layout");
    ASSERT_MSG(out.offer_hot_reload, "offers hot reload when hen_reload==1");
    ASSERT_MSG(out.kaihen_backup_dir[0] != '\0', "created dated /kaihen/backups/<ts>");

    // Verify libkaihen SDK was NOT copied to SD, and hen/main was updated
    char sdk_check[PATH_BUF_SIZE];
    makeSdPath(sdk_check, sizeof(sdk_check), "kaihen/bin/libkaihen/libkaihen.a");
    ASSERT_MSG(!fileExists(sdk_check), "libkaihen SDK skipped");
    char* new_hen = readFileText(old_hen, 64, NULL);
    ASSERT_MSG(new_hen && strcmp(new_hen, "OKAIHEN_HEN_NEW") == 0, "okaihen hen/main installed");
    free(new_hen);

    // Rollback okaihen -> restores OLD_HEN_BIN
    ASSERT_MSG(installerRollbackRepo(store, (unsigned)ok_idx, NULL, NULL, NULL, &out), "rollback okaihen");
    char* rest_hen = readFileText(old_hen, 64, NULL);
    ASSERT_MSG(rest_hen && strcmp(rest_hen, "OLD_HEN_BIN") == 0, "okaihen rollback restored old hen/main");
    free(rest_hen);

    printf("[PASS] zip_extract golden protection (standin.nso/saves/cfg) & okaihen layout + backup + rollback\n");
}

static void testCatalogMergeIndexAndBulk(StoreState* store) {
    ASSERT_MSG(storeFindById(store, "bravestore") >= 0, "bravestore default repo exists");
    ASSERT_MSG(store->settings.theme == Theme_NintendoLight, "default theme is Nintendo Light");
    ASSERT_MSG(store->settings.view_mode == View_Grid, "default view mode is Grid");

    const char* merge_json =
        "{\"repos\":["
        "{\"id\":\"bravestore\",\"name\":\"Dup\",\"repo\":\"ygecesefa/BraveStore\",\"category\":\"Tool\",\"asset_pattern\":\"*.nro\",\"install_mode\":\"direct_nro\",\"target_path\":\"/switch/bravestore.nro\"},"
        "{\"id\":\"custom-test-tool\",\"name\":\"Custom Tool\",\"repo\":\"example/custom-tool\",\"category\":\"Tool\",\"asset_pattern\":\"*.nro\",\"install_mode\":\"direct_nro\",\"target_path\":\"/switch/custom.nro\"}"
        "]}";
    unsigned skipped = 0;
    unsigned added = storeMergeReposJson(store, merge_json, &skipped);
    ASSERT_MSG(added == 1, "merged 1 new repo");
    ASSERT_MSG(skipped == 1, "skipped duplicate bravestore");
    ASSERT_MSG(storeFindByRepo(store, "EXAMPLE/CUSTOM-TOOL") >= 0, "case-insensitive repo lookup");

    const char* idx_json =
        "{\"schema_version\":1,\"releases\":{"
        "\"bravestore\":{\"tag\":\"v0.3.0\",\"prerelease\":false,\"published_at\":\"2026-12-30\","
        "\"asset_name\":\"bravestore.nro\",\"asset_size\":555000,"
        "\"download_url\":\"https://github.com/ygecesefa/BraveStore/releases/download/v0.3.0/bravestore.nro\","
        "\"asset_sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
        "\"checksum_url\":\"\",\"changelog\":\"Nintendo Store theme\"}}}";
    unsigned matched = storeApplyCatalogIndexJson(store, idx_json);
    ASSERT_MSG(matched == 1, "index matched bravestore");
    int bidx = storeFindById(store, "bravestore");
    ASSERT_MSG(bidx >= 0 && store->items[bidx].remote.ok, "bravestore remote populated");
    ASSERT_MSG(strcmp(store->items[bidx].remote.tag, "v0.3.0") == 0, "bravestore tag matched");
    ASSERT_MSG(store->items[bidx].remote.asset_size == 555000, "bravestore size matched");

    const char* bulk_txt =
        "# comment\n"
        "foo/bar\n"
        "baz/qux | Emulator\n"
        "one/two, three/four\n";
    writeRawFile(BULK_TXT_FILE, bulk_txt, strlen(bulk_txt));
    ASSERT_MSG(storeCountSdBulkEntries() == 4, "counted 4 bulk txt entries");
    printf("[PASS] catalog merge, index.json apply, defaults, and bulk TXT count\n");
}

int main(void) {
    removeTree(SD_ROOT);
    makeDirs(SD_ROOT);

    testGlobAndProtection();
    testSha256SumsAndGithubJson();

    StoreState store;
    storeInit(&store);
    ASSERT_MSG(store.count == 64, "64 curated default Switch 2 repos created");
    ASSERT_MSG(fileExists(REPOS_FILE), "repos.json written");
    ASSERT_MSG(fileExists(BULK_TXT_FILE), "bulk_repos.txt template written");

    testDirectNroAndRollback(&store);
    testZipProtectedAndKaihenLayouts(&store);
    testCatalogMergeIndexAndBulk(&store);

    removeTree(SD_ROOT);
    printf("ALL BRAVESTORE HOST TESTS PASSED!\n");
    return 0;
}

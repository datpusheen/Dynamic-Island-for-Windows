#include ".build/localsend_core.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::cerr << "  FAIL [" << __FILE__ << ":" << __LINE__ << "]: " << #expr \
                      << "\n";                                                      \
            return false;                                                           \
        }                                                                           \
    } while (false)

void RunTest(const char* name, bool (*fn)()) {
    if (fn()) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "Test failed: " << name << "\n";
    }
}

std::wstring MakeTempDir(const std::wstring& tag) {
    wchar_t tmpBase[MAX_PATH] = {};
    DWORD len = GetTempPathW(MAX_PATH, tmpBase);
    if (len == 0 || len >= MAX_PATH) return L"";
    std::wstring dir = std::wstring(tmpBase) + L"di_localsend_test_" + tag + L"_" +
                       std::to_wstring(GetCurrentProcessId()) + L"_" +
                       std::to_wstring(GetTickCount64());
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void RemoveDirRecursive(const std::wstring& dir) {
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    std::wstring pattern = dir + L"\\*";
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            std::wstring child = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                    RemoveDirectoryW(child.c_str());
                } else {
                    RemoveDirRecursive(child);
                }
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(dir.c_str());
}

bool WriteBytesFile(const std::wstring& path, const std::string& content) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = TRUE;
    if (!content.empty()) {
        ok = WriteFile(h, content.data(), DWORD(content.size()), &written, nullptr);
    }
    CloseHandle(h);
    return ok && written == content.size();
}

bool TestSanitizeRelativePathAccepts() {
    std::wstring out;
    CHECK(LocalSendCore::SanitizeRelativePath("photo.png", &out));
    CHECK(out == L"photo.png");

    CHECK(LocalSendCore::SanitizeRelativePath("vacation/day 1/img.jpg", &out));
    CHECK(out == L"vacation\\day 1\\img.jpg");

    // UTF-8: "ảnh/tài liệu.pdf"
    const std::string vn = "\xE1\xBA\xA3nh/t\xC3\xA0i li\xE1\xBB\x87u.pdf";
    CHECK(LocalSendCore::SanitizeRelativePath(vn, &out));
    CHECK(out == L"\u1EA3nh\\t\u00E0i li\u1EC7u.pdf");

    CHECK(LocalSendCore::SanitizeRelativePath("sub\\nested\\file.tar.gz", &out));
    CHECK(out == L"sub\\nested\\file.tar.gz");
    return true;
}

bool TestSanitizeRelativePathRejects() {
    std::wstring out;
    const char* badList[] = {
        "",
        "../secret.txt",
        "a/../../b",
        "/abs.txt",
        "\\abs.txt",
        "C:/win.ini",
        "bad:name.txt",
        "report. ",
        "report.",
        "dir /file.txt",
        "dir./file.txt",
        "con.png",
        "CON .png",
        "nul   .txt",
        "a/NUL/b.txt",
        "lpt9.tar.gz",
        "CON",
        "PRN",
        "AUX",
        "NUL",
        "COM1",
        "COM9",
        "LPT1",
        "LPT9",
        "com5.txt",
        "aux.log",
        ".",
        "..",
        "a/./b",
        "a//b",
        "a/",
        "bad*char.txt",
        "bad?char.txt",
        "bad\"char.txt",
        "bad<char.txt",
        "bad>char.txt",
        "bad|char.txt",
    };
    for (const char* raw : badList) {
        out = L"sentinel";
        CHECK(!LocalSendCore::SanitizeRelativePath(raw, &out));
    }

    const std::string ctrl("a\x01" "b.txt", 7);
    CHECK(!LocalSendCore::SanitizeRelativePath(ctrl, &out));

    const std::string nulByte("a\0b.txt", 7);
    CHECK(!LocalSendCore::SanitizeRelativePath(nulByte, &out));
    return true;
}

bool TestValidatePrepareBatch() {
    std::vector<LocalSendCore::FileEntry> files;
    LocalSendCore::FileEntry f1;
    f1.id = "id1";
    f1.fileName = "ok/photo.png";
    f1.size = 10;

    LocalSendCore::FileEntry f2;
    f2.id = "id2";
    f2.fileName = "ảnh/tài liệu.pdf";
    f2.size = 20;

    files.push_back(f1);
    files.push_back(f2);

    std::vector<std::wstring> rels;
    CHECK(LocalSendCore::ValidatePrepareBatch(files, &rels));
    CHECK(rels.size() == 2);
    CHECK(rels[0] == L"ok\\photo.png");
    CHECK(rels[1] == L"\u1EA3nh\\t\u00E0i li\u1EC7u.pdf");

    // All-or-nothing rejection on invalid entry
    const char* badNames[] = {"con.png", "report. ", "dir /file.txt", "a/NUL/b.txt", "../x.txt"};
    for (const char* badName : badNames) {
        files[1].fileName = badName;
        rels = {L"stale"};
        CHECK(!LocalSendCore::ValidatePrepareBatch(files, &rels));
        CHECK(rels.empty());
    }

    // Empty batch rejected
    files.clear();
    rels = {L"stale"};
    CHECK(!LocalSendCore::ValidatePrepareBatch(files, &rels));
    CHECK(rels.empty());
    return true;
}

bool TestResolveUniqueFilePath() {
    std::wstring root = MakeTempDir(L"unique");
    CHECK(!root.empty());

    bool ok = true;
    auto checkImpl = [&]() -> bool {
        CHECK(LocalSendCore::ResolveUniqueFilePath(root, L"file.txt") ==
              root + L"\\file.txt");

        CHECK(WriteBytesFile(root + L"\\file.txt", "a"));
        CHECK(LocalSendCore::ResolveUniqueFilePath(root, L"file.txt") ==
              root + L"\\file (1).txt");

        CHECK(WriteBytesFile(root + L"\\file (1).txt", "b"));
        CHECK(LocalSendCore::ResolveUniqueFilePath(root, L"file.txt") ==
              root + L"\\file (2).txt");

        CreateDirectoryW((root + L"\\sub").c_str(), nullptr);
        CHECK(WriteBytesFile(root + L"\\sub\\file.txt", "c"));
        CHECK(LocalSendCore::ResolveUniqueFilePath(root, L"sub\\file.txt") ==
              root + L"\\sub\\file (1).txt");

        CHECK(WriteBytesFile(root + L"\\README", "d"));
        CHECK(LocalSendCore::ResolveUniqueFilePath(root, L"README") ==
              root + L"\\README (1)");
        return true;
    };
    ok = checkImpl();
    RemoveDirRecursive(root);
    return ok;
}

bool TestJsonRoundTrips() {
    LocalSendCore::PeerInfo self;
    self.alias = "Máy tính \"A\"\nLine2";
    self.model = "Windows PC";
    self.deviceType = "desktop";
    self.fingerprint = "ABCDEF123456";
    self.port = 53317;
    self.protocol = "https";
    self.download = true;

    const std::string annTrue = LocalSendCore::BuildAnnouncementJson(self, true);
    LocalSendCore::PeerInfo parsedPeer;
    bool announceOut = false;
    CHECK(LocalSendCore::ParseAnnouncementJson(annTrue, &parsedPeer, &announceOut));
    CHECK(announceOut == true);
    CHECK(parsedPeer.alias == self.alias);
    CHECK(parsedPeer.model == self.model);
    CHECK(parsedPeer.deviceType == self.deviceType);
    CHECK(parsedPeer.fingerprint == self.fingerprint);
    CHECK(parsedPeer.port == 53317);
    CHECK(parsedPeer.protocol == "https");
    CHECK(parsedPeer.download == true);

    const std::string annFalse = LocalSendCore::BuildAnnouncementJson(self, false);
    CHECK(LocalSendCore::ParseAnnouncementJson(annFalse, &parsedPeer, &announceOut));
    CHECK(announceOut == false);

    LocalSendCore::FileEntry e1;
    e1.id = "f1";
    e1.fileName = "ảnh/tài \"liệu\".pdf";
    e1.fileType = "application/pdf";
    e1.size = 5000000123ULL;
    e1.sha256 = "deadbeef";
    e1.preview = "line1\nline2\\slash";

    LocalSendCore::FileEntry e2;
    e2.id = "f2";
    e2.fileName = "empty.txt";
    e2.fileType = "text/plain";
    e2.size = 0;

    std::vector<LocalSendCore::FileEntry> reqFiles = {e1, e2};
    const std::string prepReqJson = LocalSendCore::BuildPrepareUploadJson(self, reqFiles);
    LocalSendCore::PrepareUploadRequest reqOut;
    CHECK(LocalSendCore::ParsePrepareUploadRequest(prepReqJson, &reqOut));
    CHECK(reqOut.sender.alias == self.alias);
    CHECK(reqOut.sender.fingerprint == self.fingerprint);
    CHECK(reqOut.sender.port == 53317);
    CHECK(reqOut.files.size() == 2);
    CHECK(reqOut.files[0].id == "f1");
    CHECK(reqOut.files[0].fileName == e1.fileName);
    CHECK(reqOut.files[0].fileType == e1.fileType);
    CHECK(reqOut.files[0].size == e1.size);
    CHECK(reqOut.files[0].sha256 == e1.sha256);
    CHECK(reqOut.files[0].preview == e1.preview);
    CHECK(reqOut.files[1].id == "f2");
    CHECK(reqOut.files[1].size == 0);

    LocalSendCore::PrepareUploadResponse resp;
    resp.sessionId = "sess-42";
    resp.fileTokens = {{"f1", "tok-1"}, {"f2", "tok-2"}};
    const std::string respJson = LocalSendCore::BuildPrepareUploadResponseJson(resp);
    LocalSendCore::PrepareUploadResponse respOut;
    CHECK(LocalSendCore::ParsePrepareUploadResponse(respJson, &respOut));
    CHECK(respOut.sessionId == "sess-42");
    CHECK(respOut.fileTokens.size() == 2);
    CHECK(respOut.fileTokens[0].first == "f1");
    CHECK(respOut.fileTokens[0].second == "tok-1");
    CHECK(respOut.fileTokens[1].first == "f2");
    CHECK(respOut.fileTokens[1].second == "tok-2");

    // Invalid JSON and oversized payload rejection
    CHECK(!LocalSendCore::ParseAnnouncementJson("{bad", &parsedPeer));
    CHECK(!LocalSendCore::ParsePrepareUploadRequest("{bad", &reqOut));
    CHECK(!LocalSendCore::ParsePrepareUploadResponse("{bad", &respOut));

    std::string oversized(LocalSendCore::kMaxPrepareJsonBytes + 1, ' ');
    CHECK(!LocalSendCore::ParsePrepareUploadRequest(oversized, &reqOut));
    return true;
}

bool TestHttpRequestHeadAndQuery() {
    const std::string raw =
        "POST /api/localsend/v2/upload?sessionId=s%2D1&fileId=f%2F2&token=abc%3D%3D HTTP/1.1\r\n"
        "Host: 127.0.0.1:53317\r\n"
        "Content-Length: 1024\r\n"
        "Transfer-Encoding: gzip, Chunked\r\n"
        "Expect: 100-Continue\r\n"
        "X-Custom-Header:   trimmed value  \r\n"
        "\r\n";

    LocalSendCore::HttpRequestHead head;
    CHECK(LocalSendCore::ParseHttpRequestHead(raw, &head));
    CHECK(head.method == "POST");
    CHECK(head.path == "/api/localsend/v2/upload");
    CHECK(head.query == "sessionId=s%2D1&fileId=f%2F2&token=abc%3D%3D");
    CHECK(LocalSendCore::GetQueryParam(head.query, "sessionId") == "s-1");
    CHECK(LocalSendCore::GetQueryParam(head.query, "fileId") == "f/2");
    CHECK(LocalSendCore::GetQueryParam(head.query, "token") == "abc==");
    CHECK(LocalSendCore::GetQueryParam(head.query, "missing").empty());
    CHECK(LocalSendCore::GetHeaderValue(head, "host") == "127.0.0.1:53317");
    CHECK(LocalSendCore::GetHeaderValue(head, "x-custom-header") == "trimmed value");
    CHECK(head.hasContentLength);
    CHECK(head.contentLength == 1024);
    CHECK(head.chunked);
    CHECK(head.expectContinue);
    CHECK(LocalSendCore::UrlDecode("a%20b%2Fc%ZZ") == "a b/c%ZZ");

    LocalSendCore::HttpRequestHead badHead;
    CHECK(!LocalSendCore::ParseHttpRequestHead("BADREQUESTLINE\r\n\r\n", &badHead));
    CHECK(!LocalSendCore::ParseHttpRequestHead("GET / HTTP/1.999\r\nHost: x\r\n\r\n", &badHead));
    CHECK(!LocalSendCore::ParseHttpRequestHead("GET / HTTP/1.1 extra\r\nHost: x\r\n\r\n", &badHead));
    CHECK(!LocalSendCore::ParseHttpRequestHead("GET / HTTP/1.1\nHost: x\r\n\r\n", &badHead));
    CHECK(!LocalSendCore::ParseHttpRequestHead("GET / HTTP/1.1\r\nHost: a\nContent-Length: 5\r\n\r\n", &badHead));
    CHECK(!LocalSendCore::ParseHttpRequestHead("GET / HTTP/1.1\r\nHost: a\rContent-Length: 5\r\n\r\n", &badHead));
    return true;
}

bool TestChunkedBodyDecoder() {
    {
        LocalSendCore::ChunkedBodyDecoder dec;
        const std::string wire =
            "5;ext=1\r\nHello\r\n"
            "6 ;foo=bar\r\n World\r\n"
            "1\r\n!\r\n"
            "0;last=true\r\n"
            "X-Trailer: val\r\n"
            "\r\n";
        std::string payload;
        LocalSendCore::ChunkedBodyDecoder::FeedResult res =
            LocalSendCore::ChunkedBodyDecoder::FeedResult::NeedMore;
        for (size_t i = 0; i < wire.size(); ++i) {
            const uint8_t b = static_cast<uint8_t>(wire[i]);
            res = dec.Feed(&b, 1, [&](const uint8_t* p, size_t n) {
                payload.append(reinterpret_cast<const char*>(p), n);
                return true;
            });
            if (i + 1 < wire.size()) {
                CHECK(res == LocalSendCore::ChunkedBodyDecoder::FeedResult::NeedMore);
            } else {
                CHECK(res == LocalSendCore::ChunkedBodyDecoder::FeedResult::Done);
            }
        }
        CHECK(payload == "Hello World!");
    }

    {
        LocalSendCore::ChunkedBodyDecoder dec;
        const std::string wire = "0\r\n\r\n";
        std::string payload;
        LocalSendCore::ChunkedBodyDecoder::FeedResult res =
            LocalSendCore::ChunkedBodyDecoder::FeedResult::NeedMore;
        for (size_t i = 0; i < wire.size(); ++i) {
            const uint8_t b = static_cast<uint8_t>(wire[i]);
            res = dec.Feed(&b, 1, [&](const uint8_t* p, size_t n) {
                payload.append(reinterpret_cast<const char*>(p), n);
                return true;
            });
        }
        CHECK(res == LocalSendCore::ChunkedBodyDecoder::FeedResult::Done);
        CHECK(payload.empty());
    }

    {
        LocalSendCore::ChunkedBodyDecoder dec;
        const std::string bad = "ZZ\r\n";
        auto res = dec.Feed(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(),
                            [](const uint8_t*, size_t) { return true; });
        CHECK(res == LocalSendCore::ChunkedBodyDecoder::FeedResult::Error);
    }

    {
        LocalSendCore::ChunkedBodyDecoder dec;
        const std::string wire = "5\r\nHello\r\n0\r\n\r\n";
        auto res = dec.Feed(reinterpret_cast<const uint8_t*>(wire.data()), wire.size(),
                            [](const uint8_t*, size_t) { return false; });
        CHECK(res == LocalSendCore::ChunkedBodyDecoder::FeedResult::Error);
    }
    return true;
}

bool TestCollectDropPayload() {
    std::wstring root = MakeTempDir(L"drop");
    CHECK(!root.empty());

    auto checkImpl = [&]() -> bool {
        // 1. Empty folder tree -> false with clear error
        std::wstring emptyRoot = root + L"\\empty_root";
        CreateDirectoryW(emptyRoot.c_str(), nullptr);
        CreateDirectoryW((emptyRoot + L"\\sub1").c_str(), nullptr);
        CreateDirectoryW((emptyRoot + L"\\sub1\\sub2").c_str(), nullptr);

        std::vector<LocalSendCore::FileEntry> entries;
        std::wstring err;
        CHECK(!LocalSendCore::CollectDropPayload({emptyRoot}, &entries, &err));
        CHECK(!err.empty());
        CHECK(entries.empty());

        // 2. 0-byte file succeeds
        std::wstring zeroFile = root + L"\\zero.bin";
        CHECK(WriteBytesFile(zeroFile, ""));
        entries.clear();
        err.clear();
        CHECK(LocalSendCore::CollectDropPayload({zeroFile}, &entries, &err));
        CHECK(entries.size() == 1);
        CHECK(entries[0].fileName == "zero.bin");
        CHECK(entries[0].size == 0);
        CHECK(entries[0].sourcePath == zeroFile);

        // 3. Nested folder tree preserves forward-slash relative path
        std::wstring tree = root + L"\\tree";
        CreateDirectoryW(tree.c_str(), nullptr);
        CreateDirectoryW((tree + L"\\sub").c_str(), nullptr);
        CHECK(WriteBytesFile(tree + L"\\a.txt", "hello"));
        CHECK(WriteBytesFile(tree + L"\\sub\\b.png", ""));
        entries.clear();
        err.clear();
        CHECK(LocalSendCore::CollectDropPayload({tree}, &entries, &err));
        CHECK(entries.size() == 2);
        bool sawA = false;
        bool sawB = false;
        for (const auto& e : entries) {
            if (e.fileName == "tree/a.txt" && e.size == 5) sawA = true;
            if (e.fileName == "tree/sub/b.png" && e.size == 0) sawB = true;
        }
        CHECK(sawA && sawB);
        return true;
    };

    bool ok = checkImpl();
    RemoveDirRecursive(root);
    return ok;
}

bool TestFormattingAndMime() {
    CHECK(LocalSendCore::GuessMimeType(L"photo.PNG") == "image/png");
    CHECK(LocalSendCore::GuessMimeType(L"doc.pdf") == "application/pdf");
    CHECK(LocalSendCore::GuessMimeType(L"archive.unknown") == "application/octet-stream");

    LocalSendCore::FileEntry f1;
    f1.fileName = "photo.png";
    f1.size = 1536;
    std::wstring s1 = LocalSendCore::FormatTransferSummary({f1});
    CHECK(s1.find(L"photo.png") != std::wstring::npos);

    LocalSendCore::FileEntry f2;
    f2.fileName = "b.txt";
    f2.size = 2048;
    std::wstring s2 = LocalSendCore::FormatTransferSummary({f1, f2});
    CHECK(s2.find(L"2 files") != std::wstring::npos);

    CHECK(LocalSendCore::FormatSpeed(512.0).find(L"B/s") != std::wstring::npos);
    CHECK(LocalSendCore::FormatSpeed(2048.0).find(L"KB/s") != std::wstring::npos);
    CHECK(LocalSendCore::FormatSpeed(5.0 * 1024.0 * 1024.0).find(L"MB/s") != std::wstring::npos);
    CHECK(LocalSendCore::FormatSpeed(-5.0).find(L"0 B/s") != std::wstring::npos);
    return true;
}

}  // namespace

int main() {
    RunTest("SanitizeRelativePathAccepts", TestSanitizeRelativePathAccepts);
    RunTest("SanitizeRelativePathRejects", TestSanitizeRelativePathRejects);
    RunTest("ValidatePrepareBatch", TestValidatePrepareBatch);
    RunTest("ResolveUniqueFilePath", TestResolveUniqueFilePath);
    RunTest("JsonRoundTrips", TestJsonRoundTrips);
    RunTest("HttpRequestHeadAndQuery", TestHttpRequestHeadAndQuery);
    RunTest("ChunkedBodyDecoder", TestChunkedBodyDecoder);
    RunTest("CollectDropPayload", TestCollectDropPayload);
    RunTest("FormattingAndMime", TestFormattingAndMime);

    std::cout << g_passed << "/" << (g_passed + g_failed) << " passed\n";
    return g_failed == 0 ? 0 : 1;
}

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
    CHECK(head.hasTransferEncoding);
    CHECK(head.invalidTransferEncoding);
    CHECK(head.chunked);
    CHECK(head.expectContinue);
    CHECK(LocalSendCore::UrlDecode("a%20b%2Fc%ZZ") == "a b/c%ZZ");

    // Strict RFC 9112 Transfer-Encoding validation cases
    {
        LocalSendCore::HttpRequestHead h;
        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: Chunked\r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.chunked && !h.invalidTransferEncoding);

        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: notchunked\r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.invalidTransferEncoding && !h.chunked);

        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked, gzip\r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.invalidTransferEncoding && !h.chunked);

        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked, chunked\r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.invalidTransferEncoding);

        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: gzip\r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.invalidTransferEncoding && !h.chunked);

        CHECK(LocalSendCore::ParseHttpRequestHead(
            "POST /x HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: \r\n\r\n", &h));
        CHECK(h.hasTransferEncoding && h.invalidTransferEncoding && !h.chunked);
    }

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

bool IsLowerHex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!ok) return false;
    }
    return true;
}

bool TestSha256AndRandomHex() {
    const std::string emptyHex = LocalSendCore::Sha256Hex(reinterpret_cast<const uint8_t*>(""), 0);
    CHECK(emptyHex == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(LocalSendCore::Sha256Hex(nullptr, 0) == emptyHex);

    const std::string abc = "abc";
    const std::string abcHex =
        LocalSendCore::Sha256Hex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size());
    CHECK(abcHex == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // Streaming Sha256Hasher across arbitrary chunk sizes matches one-shot Sha256Hex
    std::vector<uint8_t> data(131072);
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>((i * 73 + (i >> 7) * 19 + 11) & 0xFF);
    }
    const std::string expected = LocalSendCore::Sha256Hex(data.data(), data.size());
    CHECK(IsLowerHex64(expected));

    const size_t chunkSizes[] = {0, 1, 7, 63, 64, 65, 513, 4096, 16384, 3333};
    LocalSendCore::Sha256Hasher hasher;
    CHECK(hasher.Init());
    size_t pos = 0;
    size_t step = 0;
    while (pos < data.size()) {
        const size_t chunk = std::min(chunkSizes[step % (sizeof(chunkSizes) / sizeof(chunkSizes[0]))],
                                      data.size() - pos);
        ++step;
        CHECK(hasher.Update(chunk == 0 ? nullptr : data.data() + pos, chunk));
        pos += chunk;
    }
    std::string streamHex;
    CHECK(hasher.FinishHex(&streamHex));
    CHECK(streamHex == expected);

    // RandomHex
    CHECK(LocalSendCore::RandomHex(0).empty());
    const std::string r1 = LocalSendCore::RandomHex(32);
    const std::string r2 = LocalSendCore::RandomHex(32);
    CHECK(IsLowerHex64(r1));
    CHECK(IsLowerHex64(r2));
    CHECK(r1 != r2);
    return true;
}

bool TestCertIdentityPersistence() {
    std::wstring dirTls = MakeTempDir(L"cert_tls");
    std::wstring dirPlain = MakeTempDir(L"cert_plain");
    CHECK(!dirTls.empty() && !dirPlain.empty());

    auto checkImpl = [&]() -> bool {
        // 1. HTTPS persisted cert
        std::string firstFp;
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirTls, true));
            CHECK(id.CertContext() != nullptr);
            CHECK(IsLowerHex64(id.Fingerprint()));
            const std::string computed = LocalSendCore::Sha256Hex(
                id.CertContext()->pbCertEncoded, id.CertContext()->cbCertEncoded);
            CHECK(id.Fingerprint() == computed);
            firstFp = id.Fingerprint();
            id.Shutdown();
            CHECK(id.CertContext() == nullptr);
        }

        // 2. Reload yields exact same fingerprint
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirTls, true));
            CHECK(id.CertContext() != nullptr);
            CHECK(id.Fingerprint() == firstFp);
            id.Shutdown();
        }

        // 3. Corrupt persisted DPAPI PFX blob -> regenerates cleanly
        const std::wstring dpapiPath = dirTls + L"\\localsend-cert.dpapi";
        CHECK(GetFileAttributesW(dpapiPath.c_str()) != INVALID_FILE_ATTRIBUTES);
        CHECK(WriteBytesFile(dpapiPath, "corrupted-dpapi-pfx-payload-1234567890"));
        std::string regenFp;
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirTls, true));
            CHECK(id.CertContext() != nullptr);
            CHECK(IsLowerHex64(id.Fingerprint()));
            const std::string computed = LocalSendCore::Sha256Hex(
                id.CertContext()->pbCertEncoded, id.CertContext()->cbCertEncoded);
            CHECK(id.Fingerprint() == computed);
            CHECK(id.Fingerprint() != firstFp);
            regenFp = id.Fingerprint();
            id.Shutdown();
        }
        // Reload after regeneration persists the new cert
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirTls, true));
            CHECK(id.Fingerprint() == regenFp);
            id.Shutdown();
        }

        // 4. HTTP (encryptionEnabled = false) persists random 64-char hex ID
        std::string plainFp;
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirPlain, false));
            CHECK(id.CertContext() == nullptr);
            CHECK(IsLowerHex64(id.Fingerprint()));
            plainFp = id.Fingerprint();
            id.Shutdown();
        }
        const std::wstring idPath = dirPlain + L"\\localsend-id.txt";
        CHECK(GetFileAttributesW(idPath.c_str()) != INVALID_FILE_ATTRIBUTES);
        {
            LocalSendCore::CertIdentity id;
            CHECK(id.Initialize(dirPlain, false));
            CHECK(id.CertContext() == nullptr);
            CHECK(id.Fingerprint() == plainFp);
            id.Shutdown();
        }
        return true;
    };

    bool ok = checkImpl();
    RemoveDirRecursive(dirTls);
    RemoveDirRecursive(dirPlain);
    return ok;
}

bool TestSchannelWinHttpLoopback128KB() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    std::wstring tempDir = MakeTempDir(L"tls_loopback");
    if (tempDir.empty()) {
        WSACleanup();
        return false;
    }

    auto cleanupDirsAndWsa = [&]() {
        RemoveDirRecursive(tempDir);
        WSACleanup();
    };

    LocalSendCore::CertIdentity cert;
    if (!cert.Initialize(tempDir, true) || !cert.CertContext()) {
        std::cerr << "  CertIdentity::Initialize failed in loopback test\n";
        cert.Shutdown();
        cleanupDirsAndWsa();
        return false;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        cert.Shutdown();
        cleanupDirsAndWsa();
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listenSock, 1) != 0) {
        closesocket(listenSock);
        cert.Shutdown();
        cleanupDirsAndWsa();
        return false;
    }

    int addrLen = sizeof(addr);
    if (getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen) != 0) {
        closesocket(listenSock);
        cert.Shutdown();
        cleanupDirsAndWsa();
        return false;
    }
    const INTERNET_PORT port = static_cast<INTERNET_PORT>(ntohs(addr.sin_port));

    constexpr size_t kPayloadSize = 128 * 1024;
    std::vector<uint8_t> payload(kPayloadSize);
    for (size_t i = 0; i < kPayloadSize; ++i) {
        payload[i] = static_cast<uint8_t>((i * 131 + (i >> 8) * 17 + 3) & 0xFF);
    }

    std::atomic<bool> serverOk{false};
    std::string serverErr;
    std::thread serverThread([&]() {
        SOCKET clientSock = accept(listenSock, nullptr, nullptr);
        if (clientSock == INVALID_SOCKET) {
            serverErr = "accept failed";
            return;
        }
        LocalSendCore::SchannelSession tls;
        if (!tls.AcceptHandshake(clientSock, cert.CertContext(), 10000)) {
            serverErr = "AcceptHandshake failed";
            closesocket(clientSock);
            return;
        }

        // Read HTTP headers + body in odd-sized chunks to exercise leftover & SECBUFFER_EXTRA paths.
        std::string headAndExtra;
        size_t headerEnd = std::string::npos;
        uint8_t buf[1023];
        while (headerEnd == std::string::npos && headAndExtra.size() < 65536) {
            int n = tls.Read(buf, int(sizeof(buf)));
            if (n <= 0) {
                serverErr = "Read failed while reading headers";
                tls.Shutdown();
                closesocket(clientSock);
                return;
            }
            headAndExtra.append(reinterpret_cast<const char*>(buf), size_t(n));
            headerEnd = headAndExtra.find("\r\n\r\n");
        }
        if (headerEnd == std::string::npos) {
            serverErr = "Header terminator not found";
            tls.Shutdown();
            closesocket(clientSock);
            return;
        }

        LocalSendCore::HttpRequestHead head;
        if (!LocalSendCore::ParseHttpRequestHead(headAndExtra.substr(0, headerEnd + 4), &head) ||
            head.method != "POST" || !head.hasContentLength || head.contentLength != kPayloadSize) {
            serverErr = "Invalid HTTP request head";
            tls.Shutdown();
            closesocket(clientSock);
            return;
        }

        std::vector<uint8_t> body;
        body.reserve(kPayloadSize);
        const size_t already = headAndExtra.size() - (headerEnd + 4);
        if (already > 0) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(headAndExtra.data() + headerEnd + 4);
            body.insert(body.end(), p, p + std::min(already, kPayloadSize));
        }
        while (body.size() < kPayloadSize) {
            int n = tls.Read(buf, int(sizeof(buf)));
            if (n <= 0) {
                serverErr = "Read failed while reading body";
                tls.Shutdown();
                closesocket(clientSock);
                return;
            }
            const size_t take = std::min(size_t(n), kPayloadSize - body.size());
            body.insert(body.end(), buf, buf + take);
        }

        if (body != payload) {
            serverErr = "Server received corrupted payload";
            tls.Shutdown();
            closesocket(clientSock);
            return;
        }

        const std::string respHead =
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: application/octet-stream\r\n"
            "Content-Length: " + std::to_string(body.size()) + "\r\n"
            "Connection: close\r\n\r\n";
        if (!tls.WriteAll(reinterpret_cast<const uint8_t*>(respHead.data()), respHead.size()) ||
            !tls.WriteAll(body.data(), body.size())) {
            serverErr = "WriteAll failed";
            tls.Shutdown();
            closesocket(clientSock);
            return;
        }

        tls.Shutdown();
        closesocket(clientSock);
        serverOk.store(true);
    });

    bool clientOk = false;
    HINTERNET hSession = nullptr;
    HINTERNET hConnect = nullptr;
    HINTERNET hRequest = nullptr;
    do {
        hSession = WinHttpOpen(L"LocalSendTest/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) break;
        WinHttpSetTimeouts(hSession, 10000, 10000, 10000, 10000);

        hConnect = WinHttpConnect(hSession, L"127.0.0.1", port, 0);
        if (!hConnect) break;

        hRequest = WinHttpOpenRequest(hConnect, L"POST", L"/echo", nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest) break;

        DWORD secFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                         SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
        if (!WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags))) {
            break;
        }

        if (!WinHttpSendRequest(hRequest, L"Content-Type: application/octet-stream\r\n", DWORD(-1),
                                payload.data(), DWORD(payload.size()), DWORD(payload.size()), 0)) {
            break;
        }
        if (!WinHttpReceiveResponse(hRequest, nullptr)) {
            break;
        }

        // Verify fingerprint (exact, uppercase, and tampered)
        if (!LocalSendCore::VerifyWinHttpServerCertFingerprint(hRequest, cert.Fingerprint())) {
            std::cerr << "  VerifyWinHttpServerCertFingerprint failed for matching fingerprint\n";
            break;
        }
        std::string upperFp = cert.Fingerprint();
        for (char& c : upperFp) {
            if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        }
        if (!LocalSendCore::VerifyWinHttpServerCertFingerprint(hRequest, upperFp)) {
            std::cerr << "  VerifyWinHttpServerCertFingerprint failed for uppercase fingerprint\n";
            break;
        }
        std::string badFp = cert.Fingerprint();
        badFp[0] = (badFp[0] == '0') ? '1' : '0';
        if (LocalSendCore::VerifyWinHttpServerCertFingerprint(hRequest, badFp)) {
            std::cerr << "  VerifyWinHttpServerCertFingerprint accepted tampered fingerprint\n";
            break;
        }

        std::vector<uint8_t> received;
        received.reserve(kPayloadSize);
        uint8_t chunk[8192];
        DWORD readBytes = 0;
        bool readFailed = false;
        for (;;) {
            readBytes = 0;
            if (!WinHttpReadData(hRequest, chunk, sizeof(chunk), &readBytes)) {
                readFailed = true;
                break;
            }
            if (readBytes == 0) break;
            received.insert(received.end(), chunk, chunk + readBytes);
        }
        if (readFailed || received != payload) {
            std::cerr << "  Echo payload mismatch: received=" << received.size()
                      << " expected=" << kPayloadSize << " readFailed=" << readFailed << "\n";
            break;
        }
        clientOk = true;
    } while (false);

    if (hRequest) WinHttpCloseHandle(hRequest);
    if (hConnect) WinHttpCloseHandle(hConnect);
    if (hSession) WinHttpCloseHandle(hSession);

    closesocket(listenSock);
    serverThread.join();
    cert.Shutdown();
    cleanupDirsAndWsa();

    if (!serverOk.load() && !serverErr.empty()) {
        std::cerr << "  Server error: " << serverErr << "\n";
    }
    CHECK(serverOk.load());
    CHECK(clientOk);
    return true;
}

uint16_t FindUnusedPortRange(uint16_t startPort, int count) {
    for (uint32_t base = startPort; base + uint32_t(count) <= 65000u; base += uint32_t(count)) {
        std::vector<SOCKET> held;
        bool allOk = true;
        for (int i = 0; i < count; ++i) {
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (s == INVALID_SOCKET) {
                allOk = false;
                break;
            }
            BOOL excl = TRUE;
            setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl),
                       sizeof(excl));
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_ANY);
            addr.sin_port = htons(static_cast<uint16_t>(base + uint32_t(i)));
            if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
                listen(s, 1) != 0) {
                closesocket(s);
                allOk = false;
                break;
            }
            held.push_back(s);
        }
        for (SOCKET s : held) closesocket(s);
        if (allOk) return static_cast<uint16_t>(base);
    }
    return 0;
}

SOCKET BindDummyListener(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 2) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

SOCKET ConnectLoopbackTcp(uint16_t port, int timeoutMs = 5000) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    DWORD tv = static_cast<DWORD>(timeoutMs);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

bool SendRawAll(SOCKET s, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = send(s, data.data() + sent, static_cast<int>(std::min<size_t>(data.size() - sent, 32768)), 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

struct SimpleHttpResp {
    int status = 0;
    bool saw100Continue = false;
    std::string rawHead;
    std::string body;
};

SimpleHttpResp ReadRawHttpResponse(SOCKET s) {
    SimpleHttpResp resp;
    std::string buf;
    char tmp[4096];
    for (;;) {
        int n = recv(s, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
        buf.append(tmp, static_cast<size_t>(n));
    }
    for (;;) {
        const size_t sep = buf.find("\r\n\r\n");
        if (sep == std::string::npos) return resp;
        std::string head = buf.substr(0, sep);
        const size_t sp1 = head.find(' ');
        const int code = (sp1 != std::string::npos && sp1 + 4 <= head.size())
                             ? std::atoi(head.c_str() + sp1 + 1)
                             : 0;
        if (code == 100) {
            resp.saw100Continue = true;
            buf.erase(0, sep + 4);
            continue;
        }
        resp.status = code;
        resp.rawHead = std::move(head);
        resp.body = buf.substr(sep + 4);
        return resp;
    }
}

SimpleHttpResp DoRawHttp(uint16_t port, const std::string& rawRequest) {
    SOCKET s = ConnectLoopbackTcp(port);
    if (s == INVALID_SOCKET) return SimpleHttpResp{};
    SimpleHttpResp resp;
    if (SendRawAll(s, rawRequest)) {
        resp = ReadRawHttpResponse(s);
    }
    closesocket(s);
    return resp;
}

SimpleHttpResp DoPostJson(uint16_t port, const std::string& pathAndQuery, const std::string& body) {
    std::string req = "POST " + pathAndQuery + " HTTP/1.1\r\n"
                      "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                      "Content-Type: application/json\r\n"
                      "Content-Length: " + std::to_string(body.size()) + "\r\n"
                      "Connection: close\r\n\r\n" + body;
    return DoRawHttp(port, req);
}

std::string EncodeChunked(const std::string& payload, size_t chunkSize) {
    std::string out;
    size_t pos = 0;
    while (pos < payload.size()) {
        const size_t take = std::min(chunkSize, payload.size() - pos);
        char hdr[32] = {};
        snprintf(hdr, sizeof(hdr), "%zx\r\n", take);
        out += hdr;
        out.append(payload.data() + pos, take);
        out += "\r\n";
        pos += take;
    }
    out += "0\r\n\r\n";
    return out;
}

bool ReadFileToString(const std::wstring& path, std::string* out) {
    if (!out) return false;
    out->clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        return false;
    }
    out->resize(static_cast<size_t>(sz.QuadPart));
    size_t pos = 0;
    while (pos < out->size()) {
        DWORD got = 0;
        const DWORD want = static_cast<DWORD>(std::min<size_t>(out->size() - pos, 65536));
        if (!ReadFile(h, out->data() + pos, want, &got, nullptr) || got == 0) {
            CloseHandle(h);
            return false;
        }
        pos += got;
    }
    CloseHandle(h);
    return true;
}

bool WaitForFileExists(const std::wstring& path, int maxMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
        Sleep(10);
    }
    return false;
}

bool WaitForFileDeleted(const std::wstring& path, int maxMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return true;
        Sleep(10);
    }
    return false;
}

LocalSendCore::PeerInfo MakeTestPeer(const std::string& alias, const std::string& fp, uint16_t port) {
    LocalSendCore::PeerInfo p;
    p.alias = alias;
    p.model = "Test PC";
    p.deviceType = "desktop";
    p.fingerprint = fp;
    p.port = port;
    p.protocol = "http";
    p.download = false;
    return p;
}

bool TestHttpServerPortFallbackAndExhaustion() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45317, 12);
    if (basePort == 0) {
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        // 1. Pre-bind P -> server falls back to P + 1
        SOCKET dummy = BindDummyListener(basePort);
        CHECK(dummy != INVALID_SOCKET);

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = false;
        cfg.getSelfInfo = [basePort]() { return MakeTestPeer("Self", "self-fp", basePort + 1); };

        LocalSendCore::HttpServer server;
        const bool started = server.Start(cfg, {});
        const uint16_t bound = server.BoundPort();
        server.Stop();
        closesocket(dummy);
        CHECK(started);
        CHECK(bound == basePort + 1);
        CHECK(server.BoundPort() == 0);

        // 2. Pre-bind P..P+10 (all 11 ports) -> Start fails cleanly with BoundPort() == 0
        std::vector<SOCKET> allHeld;
        for (int i = 0; i <= 10; ++i) {
            SOCKET s = BindDummyListener(static_cast<uint16_t>(basePort + i));
            if (s == INVALID_SOCKET) {
                for (SOCKET h : allHeld) closesocket(h);
                CHECK(false);
            }
            allHeld.push_back(s);
        }
        const bool startedExhausted = server.Start(cfg, {});
        const uint16_t boundExhausted = server.BoundPort();
        server.Stop();
        for (SOCKET h : allHeld) closesocket(h);
        CHECK(!startedExhausted);
        CHECK(boundExhausted == 0);
        return true;
    };

    const bool ok = checkImpl();
    WSACleanup();
    return ok;
}

bool TestHttpServerRegisterAndSmuggling() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45400, 12);
    if (basePort == 0) {
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        std::mutex cbMu;
        bool sawRegister = false;
        LocalSendCore::PeerInfo registeredPeer;

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = false;
        cfg.getSelfInfo = [basePort]() { return MakeTestPeer("MyDesktop", "fp-desktop-01", basePort); };

        LocalSendCore::ServerCallbacks cb;
        cb.onPeerRegistered = [&](const LocalSendCore::PeerInfo& peer) {
            std::lock_guard<std::mutex> lock(cbMu);
            sawRegister = true;
            registeredPeer = peer;
        };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, cb));
        const uint16_t port = server.BoundPort();

        const auto sender = MakeTestPeer("Phone", "fp-phone-99", 53317);
        const std::string regBody = LocalSendCore::BuildAnnouncementJson(sender, true);
        const SimpleHttpResp regResp = DoPostJson(port, "/api/localsend/v2/register", regBody);

        // Conflicting Transfer-Encoding: chunked + Content-Length -> 400 Bad Request
        const std::string smuggleReq =
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Length: 5\r\n"
            "Transfer-Encoding: chunked\r\n"
            "Connection: close\r\n\r\n"
            "5\r\nhello\r\n0\r\n\r\n";
        const SimpleHttpResp smuggleResp = DoRawHttp(port, smuggleReq);

        // Non-chunked / invalid Transfer-Encoding smuggling cases -> 400 Bad Request
        const SimpleHttpResp smuggleGzipClResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Length: 5\r\n"
            "Transfer-Encoding: gzip\r\n"
            "Connection: close\r\n\r\nhello");
        const SimpleHttpResp smuggleNotChunkedResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: notchunked\r\n"
            "Connection: close\r\n\r\n");
        const SimpleHttpResp smuggleChunkedGzipResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: chunked, gzip\r\n"
            "Connection: close\r\n\r\n");
        const SimpleHttpResp smuggleDupChunkedResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: chunked, chunked\r\n"
            "Connection: close\r\n\r\n0\r\n\r\n");
        const SimpleHttpResp smuggleMultiLineResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: chunked\r\n"
            "Transfer-Encoding: gzip\r\n"
            "Connection: close\r\n\r\n");
        const SimpleHttpResp smuggleEmptyTeResp = DoRawHttp(
            port,
            "POST /api/localsend/v2/prepare-upload HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: \r\n"
            "Connection: close\r\n\r\n");

        server.Stop();

        CHECK(regResp.status == 200);
        LocalSendCore::PeerInfo selfParsed;
        CHECK(LocalSendCore::ParseAnnouncementJson(regResp.body, &selfParsed));
        CHECK(selfParsed.alias == "MyDesktop");
        CHECK(selfParsed.fingerprint == "fp-desktop-01");
        CHECK(selfParsed.port == port);
        CHECK(sawRegister);
        CHECK(registeredPeer.alias == "Phone");
        CHECK(registeredPeer.fingerprint == "fp-phone-99");
        CHECK(registeredPeer.ip == "127.0.0.1");
        CHECK(smuggleResp.status == 400);
        CHECK(smuggleGzipClResp.status == 400);
        CHECK(smuggleNotChunkedResp.status == 400);
        CHECK(smuggleChunkedGzipResp.status == 400);
        CHECK(smuggleDupChunkedResp.status == 400);
        CHECK(smuggleMultiLineResp.status == 400);
        CHECK(smuggleEmptyTeResp.status == 400);
        return true;
    };

    const bool ok = checkImpl();
    WSACleanup();
    return ok;
}

bool TestHttpServerPrepareUploadPolicies() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45500, 12);
    std::wstring saveDir = MakeTempDir(L"prep_pol");
    if (basePort == 0 || saveDir.empty()) {
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        std::atomic<bool> sessionBusy{false};
        std::atomic<bool> blockedForPrompt{false};
        std::atomic<int> promptCount{0};
        std::atomic<bool> autoAccept{false};
        std::mutex cbMu;
        std::vector<std::thread> responderThreads;
        std::atomic<bool> holdPrompt{false};
        std::string pendingPromptSid;
        std::wstring receivedText;
        std::vector<std::wstring> receivedPaths;
        int completeCount = 0;

        LocalSendCore::HttpServer server;
        struct ThreadJoiner {
            std::mutex& mu;
            std::vector<std::thread>& threads;
            ~ThreadJoiner() {
                std::vector<std::thread> local;
                {
                    std::lock_guard<std::mutex> lock(mu);
                    local = std::move(threads);
                }
                for (auto& t : local) {
                    if (t.joinable()) t.join();
                }
            }
        } joiner{cbMu, responderThreads};
        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = false;
        cfg.quickSave = false;
        cfg.pin = "1234";
        cfg.saveFolder = saveDir;
        cfg.getSelfInfo = [basePort]() { return MakeTestPeer("Self", "self-fp", basePort); };

        LocalSendCore::ServerCallbacks cb;
        cb.isSessionBusy = [&]() { return sessionBusy.load(); };
        cb.isBusyOrBlockedForPrompt = [&]() { return blockedForPrompt.load(); };
        cb.onIncomingPrompt = [&](const std::string& sid, const LocalSendCore::PeerInfo&,
                                  const std::vector<LocalSendCore::FileEntry>&) {
            ++promptCount;
            if (holdPrompt.load()) {
                std::lock_guard<std::mutex> lock(cbMu);
                pendingPromptSid = sid;
                return;
            }
            const bool accept = autoAccept.load();
            std::lock_guard<std::mutex> lock(cbMu);
            responderThreads.emplace_back([&server, sid, accept]() {
                Sleep(15);
                server.RespondToPrompt(sid, accept);
            });
        };
        cb.onReceiveComplete = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                   const std::vector<std::wstring>& paths, const std::wstring& text) {
            std::lock_guard<std::mutex> lock(cbMu);
            ++completeCount;
            receivedPaths = paths;
            receivedText = text;
        };

        CHECK(server.Start(cfg, cb));
        const uint16_t port = server.BoundPort();

        const auto sender = MakeTestPeer("Sender", "sender-fp", 53317);
        LocalSendCore::FileEntry okFile;
        okFile.id = "f1";
        okFile.fileName = "hello.txt";
        okFile.fileType = "text/plain";
        okFile.size = 5;
        const std::string okReq = LocalSendCore::BuildPrepareUploadJson(sender, {okFile});

        // 1. Oversized Content-Length (> 1 MB) -> 413
        const std::string bigReq =
            "POST /api/localsend/v2/prepare-upload?pin=1234 HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: " + std::to_string(LocalSendCore::kMaxPrepareJsonBytes + 1) + "\r\n"
            "Connection: close\r\n\r\n";
        CHECK(DoRawHttp(port, bigReq).status == 413);

        // 1b. Oversized chunked body (> 1 MB) -> 413
        const std::string oversizedChunked =
            EncodeChunked(std::string(LocalSendCore::kMaxPrepareJsonBytes + 16, ' '), 65536);
        const std::string bigChunkedReq =
            "POST /api/localsend/v2/prepare-upload?pin=1234 HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Type: application/json\r\n"
            "Transfer-Encoding: chunked\r\n"
            "Connection: close\r\n\r\n" + oversizedChunked;
        CHECK(DoRawHttp(port, bigChunkedReq).status == 413);

        // 2. Wrong / missing PIN -> 401; valid PIN proceeds
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=wrong", okReq).status == 401);
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload", okReq).status == 401);

        // 3. isSessionBusy -> 409 Conflict
        sessionBusy.store(true);
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq).status == 409);
        sessionBusy.store(false);

        // 4. isBusyOrBlockedForPrompt with quickSave == false -> 403 immediately (no prompt)
        blockedForPrompt.store(true);
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq).status == 403);
        CHECK(promptCount.load() == 0);

        // 5. isBusyOrBlockedForPrompt with quickSave == true -> succeeds silently
        cfg.quickSave = true;
        server.UpdateConfig(cfg);
        const SimpleHttpResp qsResp = DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq);
        CHECK(qsResp.status == 200);
        CHECK(promptCount.load() == 0);
        LocalSendCore::PrepareUploadResponse qsParsed;
        CHECK(LocalSendCore::ParsePrepareUploadResponse(qsResp.body, &qsParsed));
        CHECK(server.HasActiveSession());
        server.CancelActiveSession();
        CHECK(!server.HasActiveSession());

        blockedForPrompt.store(false);
        cfg.quickSave = false;
        server.UpdateConfig(cfg);

        // 6. Invalid path in multi-file batch -> 400 (all-or-nothing)
        LocalSendCore::FileEntry badFile;
        badFile.id = "f2";
        badFile.fileName = "../escape.txt";
        badFile.fileType = "text/plain";
        badFile.size = 10;
        const std::string badReq = LocalSendCore::BuildPrepareUploadJson(sender, {okFile, badFile});
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", badReq).status == 400);
        CHECK(!server.HasActiveSession());

        // 6b. Duplicate fileId in batch -> 400 (prevents permanently stuck session)
        LocalSendCore::FileEntry dupFile;
        dupFile.id = okFile.id;
        dupFile.fileName = "second.txt";
        dupFile.fileType = "text/plain";
        dupFile.size = 5;
        const std::string dupReq = LocalSendCore::BuildPrepareUploadJson(sender, {okFile, dupFile});
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", dupReq).status == 400);
        CHECK(!server.HasActiveSession());

        // 7. Decline -> 403
        autoAccept.store(false);
        CHECK(DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq).status == 403);
        CHECK(promptCount.load() == 1);
        CHECK(!server.HasActiveSession());

        // 8. Accept file -> 200 with sessionId & token
        autoAccept.store(true);
        const SimpleHttpResp accResp = DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq);
        CHECK(accResp.status == 200);
        LocalSendCore::PrepareUploadResponse accParsed;
        CHECK(LocalSendCore::ParsePrepareUploadResponse(accResp.body, &accParsed));
        CHECK(!accParsed.sessionId.empty());
        CHECK(accParsed.fileTokens.size() == 1);
        CHECK(accParsed.fileTokens[0].first == "f1");
        CHECK(!accParsed.fileTokens[0].second.empty());
        server.CancelActiveSession();

        // 9. Text-only accept -> 204 No Content and invokes onReceiveComplete with exact textPayload
        LocalSendCore::FileEntry textEntry;
        textEntry.id = "t1";
        textEntry.fileName = "msg.txt";
        textEntry.fileType = "text/plain";
        textEntry.preview = "Xin ch\xC3\xA0o\nLine 2";
        textEntry.size = textEntry.preview.size();
        const std::string textReq = LocalSendCore::BuildPrepareUploadJson(sender, {textEntry});
        const SimpleHttpResp textResp = DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", textReq);
        CHECK(textResp.status == 204);
        CHECK(!server.HasActiveSession());
        {
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 1);
            CHECK(receivedPaths.empty());
            CHECK(receivedText == L"Xin ch\u00E0o\nLine 2");
        }

        // 10. Cancel during prompt wait clears HasActiveSession() and wakes caller immediately
        holdPrompt.store(true);
        {
            std::lock_guard<std::mutex> lock(cbMu);
            pendingPromptSid.clear();
        }
        SimpleHttpResp cancelledPromptResp;
        std::thread prepThread([&]() {
            cancelledPromptResp = DoPostJson(port, "/api/localsend/v2/prepare-upload?pin=1234", okReq);
        });
        std::string cancelSid;
        const auto waitSidDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
        while (std::chrono::steady_clock::now() < waitSidDeadline) {
            {
                std::lock_guard<std::mutex> lock(cbMu);
                if (!pendingPromptSid.empty()) {
                    cancelSid = pendingPromptSid;
                    break;
                }
            }
            Sleep(10);
        }
        CHECK(!cancelSid.empty());
        CHECK(DoPostJson(port, "/api/localsend/v2/cancel?sessionId=" + cancelSid, "").status == 200);
        prepThread.join();
        CHECK(cancelledPromptResp.status == 408);
        CHECK(!server.HasActiveSession());
        holdPrompt.store(false);

        for (auto& t : responderThreads) {
            if (t.joinable()) t.join();
        }
        server.Stop();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestHttpServerUploadFlows() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45600, 12);
    std::wstring saveDir = MakeTempDir(L"upload_flows");
    if (basePort == 0 || saveDir.empty()) {
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        std::mutex cbMu;
        int completeCount = 0;
        int progressCount = 0;
        int failCount = 0;
        std::vector<std::wstring> savedPaths;

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = false;
        cfg.quickSave = true;
        cfg.saveFolder = saveDir;
        cfg.getSelfInfo = [basePort]() { return MakeTestPeer("Self", "self-fp", basePort); };

        LocalSendCore::ServerCallbacks cb;
        cb.onReceiveProgress = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                   const std::wstring&, int, int, uint64_t, uint64_t, double) {
            std::lock_guard<std::mutex> lock(cbMu);
            ++progressCount;
        };
        cb.onReceiveComplete = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                   const std::vector<std::wstring>& paths, const std::wstring&) {
            std::lock_guard<std::mutex> lock(cbMu);
            ++completeCount;
            savedPaths = paths;
        };
        cb.onReceiveFailed = [&](const std::string&, const std::wstring&) {
            std::lock_guard<std::mutex> lock(cbMu);
            ++failCount;
        };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, cb));
        const uint16_t port = server.BoundPort();

        const auto sender = MakeTestPeer("Sender", "sender-fp", 53317);

        // Batch 1: 0-byte file + 150 KB chunked file in nested subdirectories
        std::string bigPayload(150 * 1024, '\0');
        for (size_t i = 0; i < bigPayload.size(); ++i) {
            bigPayload[i] = static_cast<char>((i * 53 + (i >> 8) * 29 + 7) & 0xFF);
        }
        const std::string bigSha = LocalSendCore::Sha256Hex(
            reinterpret_cast<const uint8_t*>(bigPayload.data()), bigPayload.size());

        LocalSendCore::FileEntry fZero;
        fZero.id = "zero";
        fZero.fileName = "empty.bin";
        fZero.fileType = "application/octet-stream";
        fZero.size = 0;

        LocalSendCore::FileEntry fBig;
        fBig.id = "big";
        fBig.fileName = "sub/deep/big.bin";
        fBig.fileType = "application/octet-stream";
        fBig.size = bigPayload.size();
        fBig.sha256 = bigSha;

        const SimpleHttpResp prepResp = DoPostJson(
            port, "/api/localsend/v2/prepare-upload",
            LocalSendCore::BuildPrepareUploadJson(sender, {fZero, fBig}));
        CHECK(prepResp.status == 200);
        LocalSendCore::PrepareUploadResponse prep;
        CHECK(LocalSendCore::ParsePrepareUploadResponse(prepResp.body, &prep));
        std::string tokZero;
        std::string tokBig;
        for (const auto& kv : prep.fileTokens) {
            if (kv.first == "zero") tokZero = kv.second;
            if (kv.first == "big") tokBig = kv.second;
        }
        CHECK(!tokZero.empty() && !tokBig.empty());

        // Wrong token -> 403 (must NOT kill active session)
        const std::string badTokReq =
            "POST /api/localsend/v2/upload?sessionId=" + prep.sessionId +
            "&fileId=zero&token=wrongtoken HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n\r\n";
        CHECK(DoRawHttp(port, badTokReq).status == 403);
        CHECK(server.HasActiveSession());

        // 0-byte upload (with Expect: 100-continue) -> 200 OK
        const std::string zeroReq =
            "POST /api/localsend/v2/upload?sessionId=" + prep.sessionId +
            "&fileId=zero&token=" + tokZero + " HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Length: 0\r\n"
            "Expect: 100-continue\r\n"
            "Connection: close\r\n\r\n";
        const SimpleHttpResp zeroResp = DoRawHttp(port, zeroReq);
        CHECK(zeroResp.saw100Continue);
        CHECK(zeroResp.status == 200);
        CHECK(server.HasActiveSession());  // waiting for second file

        // Chunked 150 KB upload into nested subdirs -> 200 OK
        const std::string chunkedBody = EncodeChunked(bigPayload, 19000);
        const std::string bigReq =
            "POST /api/localsend/v2/upload?sessionId=" + prep.sessionId +
            "&fileId=big&token=" + tokBig + " HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Transfer-Encoding: chunked\r\n"
            "Connection: close\r\n\r\n" + chunkedBody;
        CHECK(DoRawHttp(port, bigReq).status == 200);
        CHECK(!server.HasActiveSession());

        std::string readZero;
        CHECK(ReadFileToString(saveDir + L"\\empty.bin", &readZero));
        CHECK(readZero.empty());

        std::string readBig;
        CHECK(ReadFileToString(saveDir + L"\\sub\\deep\\big.bin", &readBig));
        CHECK(readBig == bigPayload);
        CHECK(GetFileAttributesW((saveDir + L"\\sub\\deep\\big.bin.localsend.part").c_str()) ==
              INVALID_FILE_ATTRIBUTES);

        {
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 1);
            CHECK(savedPaths.size() == 2);
            CHECK(progressCount > 0);
            CHECK(failCount == 0);
        }

        // Batch 2: SHA-256 mismatch -> 422 and removes .localsend.part
        LocalSendCore::FileEntry fBadSha;
        fBadSha.id = "badsha";
        fBadSha.fileName = "corrupt.bin";
        fBadSha.fileType = "application/octet-stream";
        fBadSha.size = 11;
        fBadSha.sha256 = "0000000000000000000000000000000000000000000000000000000000000000";

        const SimpleHttpResp prep2Resp = DoPostJson(
            port, "/api/localsend/v2/prepare-upload",
            LocalSendCore::BuildPrepareUploadJson(sender, {fBadSha}));
        CHECK(prep2Resp.status == 200);
        LocalSendCore::PrepareUploadResponse prep2;
        CHECK(LocalSendCore::ParsePrepareUploadResponse(prep2Resp.body, &prep2));
        const std::string badShaReq =
            "POST /api/localsend/v2/upload?sessionId=" + prep2.sessionId +
            "&fileId=badsha&token=" + prep2.fileTokens[0].second + " HTTP/1.1\r\n"
            "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
            "Content-Length: 11\r\n"
            "Connection: close\r\n\r\nhello world";
        CHECK(DoRawHttp(port, badShaReq).status == 422);
        CHECK(GetFileAttributesW((saveDir + L"\\corrupt.bin.localsend.part").c_str()) ==
              INVALID_FILE_ATTRIBUTES);
        CHECK(GetFileAttributesW((saveDir + L"\\corrupt.bin").c_str()) ==
              INVALID_FILE_ATTRIBUTES);
        CHECK(!server.HasActiveSession());
        {
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(failCount == 1);
        }

        // Subsequent prepare-upload succeeds immediately
        const SimpleHttpResp prep3Resp = DoPostJson(
            port, "/api/localsend/v2/prepare-upload",
            LocalSendCore::BuildPrepareUploadJson(sender, {fZero}));
        CHECK(prep3Resp.status == 200);
        server.CancelActiveSession();

        server.Stop();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestHttpServerCancelAndDisconnectCleanup() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45700, 12);
    std::wstring saveDir = MakeTempDir(L"cancel_disc");
    if (basePort == 0 || saveDir.empty()) {
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = false;
        cfg.quickSave = true;
        cfg.saveFolder = saveDir;
        cfg.getSelfInfo = [basePort]() { return MakeTestPeer("Self", "self-fp", basePort); };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, {}));
        const uint16_t port = server.BoundPort();

        const auto sender = MakeTestPeer("Sender", "sender-fp", 53317);
        LocalSendCore::FileEntry fLarge;
        fLarge.id = "l1";
        fLarge.fileName = "partial.bin";
        fLarge.fileType = "application/octet-stream";
        fLarge.size = 200 * 1024;
        const std::string prepJson = LocalSendCore::BuildPrepareUploadJson(sender, {fLarge});
        const std::wstring partPath = saveDir + L"\\partial.bin.localsend.part";

        // Part A: TCP drop mid-upload deletes .part and resets session
        {
            const SimpleHttpResp prepResp = DoPostJson(port, "/api/localsend/v2/prepare-upload", prepJson);
            CHECK(prepResp.status == 200);
            LocalSendCore::PrepareUploadResponse prep;
            CHECK(LocalSendCore::ParsePrepareUploadResponse(prepResp.body, &prep));

            SOCKET s = ConnectLoopbackTcp(port);
            CHECK(s != INVALID_SOCKET);
            std::string req =
                "POST /api/localsend/v2/upload?sessionId=" + prep.sessionId +
                "&fileId=l1&token=" + prep.fileTokens[0].second + " HTTP/1.1\r\n"
                "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                "Content-Length: 204800\r\n"
                "Connection: close\r\n\r\n" + std::string(10240, 'A');
            CHECK(SendRawAll(s, req));
            CHECK(WaitForFileExists(partPath, 2000));

            linger lg{1, 0};
            setsockopt(s, SOL_SOCKET, SO_LINGER, reinterpret_cast<const char*>(&lg), sizeof(lg));
            closesocket(s);

            CHECK(WaitForFileDeleted(partPath, 2000));
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
            while (server.HasActiveSession() && std::chrono::steady_clock::now() < deadline) {
                Sleep(10);
            }
            CHECK(!server.HasActiveSession());
        }

        // Part B: POST /cancel mid-upload deletes .part, clears HasActiveSession(), allows immediate next prepare
        {
            const SimpleHttpResp prepResp = DoPostJson(port, "/api/localsend/v2/prepare-upload", prepJson);
            CHECK(prepResp.status == 200);
            LocalSendCore::PrepareUploadResponse prep;
            CHECK(LocalSendCore::ParsePrepareUploadResponse(prepResp.body, &prep));

            SOCKET s = ConnectLoopbackTcp(port);
            CHECK(s != INVALID_SOCKET);
            std::string req =
                "POST /api/localsend/v2/upload?sessionId=" + prep.sessionId +
                "&fileId=l1&token=" + prep.fileTokens[0].second + " HTTP/1.1\r\n"
                "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                "Content-Length: 204800\r\n"
                "Connection: close\r\n\r\n" + std::string(10240, 'B');
            CHECK(SendRawAll(s, req));
            CHECK(WaitForFileExists(partPath, 2000));

            const SimpleHttpResp cancelResp = DoPostJson(
                port, "/api/localsend/v2/cancel?sessionId=" + prep.sessionId, "");
            CHECK(cancelResp.status == 200);
            CHECK(GetFileAttributesW(partPath.c_str()) == INVALID_FILE_ATTRIBUTES);
            CHECK(!server.HasActiveSession());

            closesocket(s);

            // Immediate subsequent prepare-upload succeeds (no stuck 409)
            const SimpleHttpResp nextResp = DoPostJson(port, "/api/localsend/v2/prepare-upload", prepJson);
            CHECK(nextResp.status == 200);
            server.CancelActiveSession();
            CHECK(!server.HasActiveSession());
        }

        server.Stop();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestHttpServerHttpsSmoke() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(45800, 12);
    std::wstring tempDir = MakeTempDir(L"https_srv");
    if (basePort == 0 || tempDir.empty()) {
        RemoveDirRecursive(tempDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(tempDir, true) && cert.CertContext() != nullptr);

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = true;
        cfg.cert = cert.CertContext();
        cfg.getSelfInfo = [&]() {
            LocalSendCore::PeerInfo p = MakeTestPeer("TlsServer", cert.Fingerprint(), basePort);
            p.protocol = "https";
            return p;
        };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, {}));
        const uint16_t port = server.BoundPort();

        bool clientOk = false;
        HINTERNET hSession = WinHttpOpen(L"LocalSendTest/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        HINTERNET hConnect = hSession ? WinHttpConnect(hSession, L"127.0.0.1", port, 0) : nullptr;
        HINTERNET hRequest = hConnect ? WinHttpOpenRequest(hConnect, L"POST", L"/api/localsend/v2/register",
                                                           nullptr, WINHTTP_NO_REFERER,
                                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           WINHTTP_FLAG_SECURE) : nullptr;
        if (hRequest) {
            WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 5000);
            DWORD secFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                             SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
            WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));
            const std::string body = LocalSendCore::BuildAnnouncementJson(
                MakeTestPeer("TlsClient", "client-fp", 53317), true);
            if (WinHttpSendRequest(hRequest, L"Content-Type: application/json\r\n", DWORD(-1),
                                   const_cast<char*>(body.data()), DWORD(body.size()),
                                   DWORD(body.size()), 0) &&
                WinHttpReceiveResponse(hRequest, nullptr) &&
                LocalSendCore::VerifyWinHttpServerCertFingerprint(hRequest, cert.Fingerprint())) {
                DWORD status = 0;
                DWORD statusSz = sizeof(status);
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSz, WINHTTP_NO_HEADER_INDEX);
                std::string respBody;
                char tmp[1024];
                DWORD got = 0;
                while (WinHttpReadData(hRequest, tmp, sizeof(tmp), &got) && got > 0) {
                    respBody.append(tmp, got);
                    got = 0;
                }
                LocalSendCore::PeerInfo selfOut;
                clientOk = (status == 200) &&
                           LocalSendCore::ParseAnnouncementJson(respBody, &selfOut) &&
                           selfOut.alias == "TlsServer";
            }
        }
        if (hRequest) WinHttpCloseHandle(hRequest);
        if (hConnect) WinHttpCloseHandle(hConnect);
        if (hSession) WinHttpCloseHandle(hSession);

        server.Stop();
        cert.Shutdown();
        CHECK(clientOk);
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(tempDir);
    WSACleanup();
    return ok;
}

bool WritePatternFile(const std::wstring& path, size_t sizeBytes, uint8_t seed) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::vector<uint8_t> buf(std::min<size_t>(sizeBytes, 65536));
    size_t offset = 0;
    bool ok = true;
    while (offset < sizeBytes) {
        const size_t chunk = std::min(buf.size(), sizeBytes - offset);
        for (size_t i = 0; i < chunk; ++i) {
            const size_t idx = offset + i;
            buf[i] = static_cast<uint8_t>((idx * 37 + (idx >> 8) * 13 + seed) & 0xFF);
        }
        DWORD written = 0;
        if (!WriteFile(h, buf.data(), static_cast<DWORD>(chunk), &written, nullptr) ||
            written != chunk) {
            ok = false;
            break;
        }
        offset += chunk;
    }
    CloseHandle(h);
    return ok;
}

bool FilesEqualByteForByte(const std::wstring& pathA, const std::wstring& pathB) {
    std::string a;
    std::string b;
    if (!ReadFileToString(pathA, &a) || !ReadFileToString(pathB, &b)) return false;
    return a == b;
}

template <typename Pred>
bool WaitUntil(Pred pred, int maxMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        Sleep(10);
    }
    return pred();
}

bool TestPeerTableUpsertAndPrune() {
    LocalSendCore::PeerTable table;
    const std::string selfFp = "aabbccddeeff00112233445566778899aabbccddeeff00112233445566778899";
    const std::string selfFpUpper = "AABBCCDDEEFF00112233445566778899AABBCCDDEEFF00112233445566778899";
    const std::string peerAFp = "1111111111111111111111111111111111111111111111111111111111111111";
    const std::string peerAFpUpper = "1111111111111111111111111111111111111111111111111111111111111111";
    const std::string peerBFp = "2222222222222222222222222222222222222222222222222222222222222222";

    // Self fingerprint (exact and uppercase) must be ignored
    LocalSendCore::PeerInfo selfPeer = MakeTestPeer("Self", selfFp, 53317);
    selfPeer.ip = "192.168.1.10";
    table.Upsert(selfPeer, selfFp, 1000);
    selfPeer.fingerprint = selfFpUpper;
    table.Upsert(selfPeer, selfFp, 2000);
    CHECK(table.Snapshot().empty());

    // Empty fingerprint must be ignored
    LocalSendCore::PeerInfo noFp = MakeTestPeer("Ghost", "", 53317);
    noFp.ip = "192.168.1.11";
    table.Upsert(noFp, selfFp, 2000);
    CHECK(table.Snapshot().empty());

    // Insert Peer A and Peer B
    LocalSendCore::PeerInfo pA = MakeTestPeer("Phone-Old", peerAFp, 53317);
    pA.ip = "192.168.1.20";
    table.Upsert(pA, selfFp, 10000);

    LocalSendCore::PeerInfo pB = MakeTestPeer("Tablet", peerBFp, 53318);
    pB.ip = "192.168.1.30";
    table.Upsert(pB, selfFp, 50000);

    CHECK(table.Snapshot().size() == 2);

    // Update Peer A by fingerprint (refresh alias, ip, port, lastSeenMs)
    LocalSendCore::PeerInfo pA2 = MakeTestPeer("Phone-New", peerAFpUpper, 53320);
    pA2.ip = "192.168.1.25";
    table.Upsert(pA2, selfFp, 20000);

    auto snap = table.Snapshot();
    CHECK(snap.size() == 2);
    bool sawA = false;
    bool sawB = false;
    for (const auto& p : snap) {
        if (p.fingerprint == peerAFp) {
            CHECK(p.alias == "Phone-New");
            CHECK(p.ip == "192.168.1.25");
            CHECK(p.port == 53320);
            CHECK(p.lastSeenMs == 20000);
            sawA = true;
        } else if (p.fingerprint == peerBFp) {
            CHECK(p.lastSeenMs == 50000);
            sawB = true;
        }
    }
    CHECK(sawA && sawB);

    // Prune at exactly 90000 ms age keeps Peer A (age == 90000)
    table.PruneStale(110000, 90000);
    CHECK(table.Snapshot().size() == 2);

    // Prune at 90001 ms age drops Peer A, keeps Peer B (age == 60001)
    table.PruneStale(110001, 90000);
    snap = table.Snapshot();
    CHECK(snap.size() == 1);
    CHECK(snap[0].fingerprint == peerBFp);
    return true;
}

bool TestDiscoveryServiceSendOnlyAndMulticastResilience() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    auto checkImpl = [&]() -> bool {
        // 1. Send-only mode Start + RecordPeer + Peers + Stop
        const std::string selfFp = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        const std::string otherFp = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

        LocalSendCore::DiscoveryConfig cfg;
        cfg.receiveEnabled = false;
        cfg.preferredPort = 54317;
        cfg.getSelfInfo = [&]() { return MakeTestPeer("SendOnly", selfFp, 0); };

        LocalSendCore::DiscoveryService disc;
        CHECK(disc.Start(cfg));

        LocalSendCore::PeerInfo selfRec = MakeTestPeer("SendOnly", selfFp, 53317);
        selfRec.ip = "192.168.1.5";
        disc.RecordPeer(selfRec);
        CHECK(disc.Peers().empty());

        LocalSendCore::PeerInfo other = MakeTestPeer("Receiver", otherFp, 53317);
        other.ip = "192.168.1.99";
        other.protocol = "https";
        disc.RecordPeer(other);

        auto peers = disc.Peers();
        CHECK(peers.size() == 1);
        CHECK(peers[0].alias == "Receiver");
        CHECK(peers[0].ip == "192.168.1.99");
        CHECK(peers[0].fingerprint == otherFp);

        disc.Stop();

        // 2. Failing IP_ADD_MEMBERSHIP on a bogus adapter must not abort subsequent adapters
        SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        CHECK(sock != INVALID_SOCKET);
        BOOL reuse = TRUE;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        sockaddr_in bindAddr{};
        bindAddr.sin_family = AF_INET;
        bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        bindAddr.sin_port = 0;
        CHECK(bind(sock, reinterpret_cast<sockaddr*>(&bindAddr), sizeof(bindAddr)) == 0);

        in_addr bogus{};
        bogus.s_addr = htonl((198u << 24) | (51u << 16) | (100u << 8) | 1u);
        in_addr fallback{};
        fallback.s_addr = htonl(INADDR_ANY);

        std::vector<in_addr> addrs = {bogus};
        const auto active = LocalSendCore::detail::EnumerateActiveIpv4Adapters();
        if (!active.empty()) {
            addrs.push_back(active[0].addr);
        } else {
            addrs.push_back(fallback);
        }

        const auto stats = LocalSendCore::detail::JoinMulticastOnAdapters(
            sock, addrs, LocalSendCore::kMulticastGroup);
        closesocket(sock);
        CHECK(stats.attempted == addrs.size());
        CHECK(stats.failed >= 1);
        return true;
    };

    const bool ok = checkImpl();
    WSACleanup();
    return ok;
}

bool TestSendClientHttpsFlows() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(46000, 12);
    std::wstring certDir = MakeTempDir(L"send_cert");
    std::wstring srcDir = MakeTempDir(L"send_src");
    std::wstring saveDir = MakeTempDir(L"send_save");
    if (basePort == 0 || certDir.empty() || srcDir.empty() || saveDir.empty()) {
        RemoveDirRecursive(certDir);
        RemoveDirRecursive(srcDir);
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(certDir, true) && cert.CertContext() != nullptr);

        std::mutex cbMu;
        std::vector<std::wstring> lastPaths;
        std::wstring lastText;
        int completeCount = 0;

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = true;
        cfg.quickSave = true;
        cfg.saveFolder = saveDir;
        cfg.cert = cert.CertContext();
        cfg.getSelfInfo = [&]() {
            LocalSendCore::PeerInfo p = MakeTestPeer("HttpsRecv", cert.Fingerprint(), basePort);
            p.protocol = "https";
            return p;
        };

        LocalSendCore::ServerCallbacks srvCb;
        srvCb.onReceiveComplete = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                      const std::vector<std::wstring>& paths,
                                      const std::wstring& text) {
            std::lock_guard<std::mutex> lock(cbMu);
            ++completeCount;
            lastPaths = paths;
            lastText = text;
        };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, srvCb));
        const uint16_t port = server.BoundPort();

        LocalSendCore::PeerInfo self = MakeTestPeer("SenderWin", "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc", 53317);
        self.protocol = "https";

        LocalSendCore::PeerInfo target = MakeTestPeer("HttpsRecv", cert.Fingerprint(), port);
        target.ip = "127.0.0.1";
        target.protocol = "https";

        // Helper to wait for SendClient completion
        struct SendResult {
            std::atomic<bool> done{false};
            std::atomic<bool> succeeded{false};
            std::atomic<bool> pinRequired{false};
            std::atomic<bool> failed{false};
            std::atomic<int> progressCalls{0};
            std::mutex mu;
            std::wstring summary;
            std::wstring reason;
        };

        auto runSend = [&](LocalSendCore::SendClient& client,
                           const LocalSendCore::PeerInfo& dst,
                           const std::vector<LocalSendCore::FileEntry>& files,
                           const std::string& pin,
                           SendResult* res) -> bool {
            LocalSendCore::SendCallbacks cb;
            cb.onProgress = [&](const std::wstring&, int, int, uint64_t, uint64_t, double) {
                ++res->progressCalls;
            };
            cb.onPinRequired = [&]() {
                res->pinRequired.store(true);
                res->done.store(true);
            };
            cb.onSuccess = [&](const std::wstring& summary) {
                {
                    std::lock_guard<std::mutex> lock(res->mu);
                    res->summary = summary;
                }
                res->succeeded.store(true);
                res->done.store(true);
            };
            cb.onFailure = [&](const std::wstring& reason) {
                {
                    std::lock_guard<std::mutex> lock(res->mu);
                    res->reason = reason;
                }
                res->failed.store(true);
                res->done.store(true);
            };
            if (!client.StartSend(self, dst, files, pin, std::move(cb))) return false;
            return WaitUntil([&]() { return res->done.load() && !client.IsSending(); }, 10000);
        };

        LocalSendCore::SendClient client;

        // 1. Single file transfer (200 KB binary) matches byte-for-byte
        const std::wstring singleSrc = srcDir + L"\\sample.bin";
        CHECK(WritePatternFile(singleSrc, 200 * 1024, 17));
        LocalSendCore::FileEntry singleEntry;
        singleEntry.id = "s1";
        singleEntry.fileName = "sample.bin";
        singleEntry.fileType = "application/octet-stream";
        singleEntry.size = 200 * 1024;
        singleEntry.sourcePath = singleSrc;
        {
            SendResult r;
            CHECK(runSend(client, target, {singleEntry}, "", &r));
            CHECK(r.succeeded.load());
            CHECK(!r.failed.load());
            CHECK(r.progressCalls.load() > 0);
            CHECK(FilesEqualByteForByte(singleSrc, saveDir + L"\\sample.bin"));
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 1);
            CHECK(lastPaths.size() == 1);
        }

        // 2. Nested folder batch preserves directory hierarchy
        CreateDirectoryW((srcDir + L"\\sub").c_str(), nullptr);
        CreateDirectoryW((srcDir + L"\\sub\\deep").c_str(), nullptr);
        const std::wstring nestedA = srcDir + L"\\sub\\a.txt";
        const std::wstring nestedB = srcDir + L"\\sub\\deep\\b.txt";
        CHECK(WriteBytesFile(nestedA, "alpha payload line\n"));
        CHECK(WritePatternFile(nestedB, 80 * 1024, 91));
        std::vector<LocalSendCore::FileEntry> batch;
        CHECK(LocalSendCore::CollectDropPayload({srcDir + L"\\sub"}, &batch, nullptr));
        CHECK(batch.size() == 2);
        {
            SendResult r;
            CHECK(runSend(client, target, batch, "", &r));
            CHECK(r.succeeded.load());
            CHECK(FilesEqualByteForByte(nestedA, saveDir + L"\\sub\\a.txt"));
            CHECK(FilesEqualByteForByte(nestedB, saveDir + L"\\sub\\deep\\b.txt"));
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 2);
            CHECK(lastPaths.size() == 2);
        }

        // 3. Text-only payload completes on 204 No Content
        LocalSendCore::FileEntry textEntry;
        textEntry.id = "txt1";
        textEntry.fileName = "message.txt";
        textEntry.fileType = "text/plain";
        textEntry.preview = "Hello LocalSend \xE2\x9C\x93\nSecond line";
        textEntry.size = textEntry.preview.size();
        textEntry.isText = true;
        {
            SendResult r;
            CHECK(runSend(client, target, {textEntry}, "", &r));
            CHECK(r.succeeded.load());
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 3);
            CHECK(lastPaths.empty());
            CHECK(lastText == L"Hello LocalSend \u2713\nSecond line");
        }

        // 4. PIN-protected server -> onPinRequired on empty/wrong, succeeds with right PIN
        cfg.pin = "4829";
        server.UpdateConfig(cfg);
        {
            SendResult rEmpty;
            CHECK(runSend(client, target, {textEntry}, "", &rEmpty));
            CHECK(rEmpty.pinRequired.load());
            CHECK(!rEmpty.succeeded.load());
            CHECK(!rEmpty.failed.load());

            SendResult rWrong;
            CHECK(runSend(client, target, {textEntry}, "0000", &rWrong));
            CHECK(rWrong.pinRequired.load());
            CHECK(!rWrong.succeeded.load());

            SendResult rGood;
            CHECK(runSend(client, target, {textEntry}, "4829", &rGood));
            CHECK(rGood.succeeded.load());
            std::lock_guard<std::mutex> lock(cbMu);
            CHECK(completeCount == 4);
        }

        server.Stop();
        cert.Shutdown();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(certDir);
    RemoveDirRecursive(srcDir);
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestSendClientPinMismatchAndCancel() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(46100, 12);
    std::wstring certDir = MakeTempDir(L"send_pin_cert");
    std::wstring srcDir = MakeTempDir(L"send_pin_src");
    std::wstring saveDir = MakeTempDir(L"send_pin_save");
    if (basePort == 0 || certDir.empty() || srcDir.empty() || saveDir.empty()) {
        RemoveDirRecursive(certDir);
        RemoveDirRecursive(srcDir);
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(certDir, true) && cert.CertContext() != nullptr);

        LocalSendCore::PeerInfo self = MakeTestPeer("Sender", "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd", 53317);
        self.protocol = "https";

        // Part A: Raw TLS server proves ZERO body bytes leave client on fingerprint mismatch
        {
            SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            CHECK(listenSock != INVALID_SOCKET);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            CHECK(bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            CHECK(listen(listenSock, 1) == 0);
            int addrLen = sizeof(addr);
            CHECK(getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
            const uint16_t rawPort = ntohs(addr.sin_port);

            std::atomic<size_t> bodyBytesReceived{0};
            std::atomic<bool> sawConnection{false};
            std::string receivedAll;
            std::mutex recvMu;
            std::thread rawServer([&]() {
                SOCKET cs = accept(listenSock, nullptr, nullptr);
                if (cs == INVALID_SOCKET) return;
                sawConnection.store(true);
                LocalSendCore::SchannelSession tls;
                if (!tls.AcceptHandshake(cs, cert.CertContext(), 5000)) {
                    closesocket(cs);
                    return;
                }
                std::string received;
                uint8_t buf[4096];
                for (;;) {
                    int n = tls.Read(buf, static_cast<int>(sizeof(buf)));
                    if (n <= 0) break;
                    received.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
                }
                const size_t sep = received.find("\r\n\r\n");
                if (sep != std::string::npos) {
                    bodyBytesReceived.store(received.size() - (sep + 4));
                }
                {
                    std::lock_guard<std::mutex> lock(recvMu);
                    receivedAll = std::move(received);
                }
                tls.Shutdown();
                closesocket(cs);
            });

            std::string badFp = cert.Fingerprint();
            badFp[0] = (badFp[0] == '0') ? '1' : '0';
            LocalSendCore::PeerInfo badTarget = MakeTestPeer("Impostor", badFp, rawPort);
            badTarget.ip = "127.0.0.1";
            badTarget.protocol = "https";

            LocalSendCore::FileEntry secret;
            secret.id = "sec1";
            secret.fileName = "secret.txt";
            secret.fileType = "text/plain";
            secret.preview = "TOP_SECRET_PAYLOAD_DO_NOT_LEAK";
            secret.size = secret.preview.size();
            secret.isText = true;

            std::atomic<bool> done{false};
            std::atomic<bool> failed{false};
            std::wstring reason;
            std::mutex rMu;

            LocalSendCore::SendClient client;
            LocalSendCore::SendCallbacks cb;
            cb.onFailure = [&](const std::wstring& msg) {
                {
                    std::lock_guard<std::mutex> lock(rMu);
                    reason = msg;
                }
                failed.store(true);
                done.store(true);
            };
            cb.onSuccess = [&](const std::wstring&) { done.store(true); };
            cb.onPinRequired = [&]() { done.store(true); };

            const bool started = client.StartSend(self, badTarget, {secret}, "SECRET_PIN_9876", std::move(cb));
            const bool finished = started && WaitUntil([&]() { return done.load() && !client.IsSending(); }, 5000);
            if (!finished) client.Cancel();
            closesocket(listenSock);
            rawServer.join();
            CHECK(started);
            CHECK(finished);

            CHECK(failed.load());
            CHECK(sawConnection.load());
            CHECK(bodyBytesReceived.load() == 0);
            {
                std::lock_guard<std::mutex> lock(recvMu);
                CHECK(receivedAll.find("pin=") == std::string::npos);
                CHECK(receivedAll.find("SECRET_PIN_9876") == std::string::npos);
                CHECK(receivedAll.find("prepare-upload") == std::string::npos);
                CHECK(receivedAll.find("TOP_SECRET_PAYLOAD_DO_NOT_LEAK") == std::string::npos);
            }
            std::lock_guard<std::mutex> lock(rMu);
            const std::string reasonUtf8 = LocalSendCore::ToUtf8(reason);
            CHECK(LocalSendCore::detail::ToLowerAscii(reasonUtf8).find("cert") != std::string::npos);
        }

        // Part B: Calling SendClient::Cancel() mid-upload aborts promptly, removes .part, clears HasActiveSession()
        {
            std::atomic<bool> sawPart{false};
            std::atomic<bool> cancelSent{false};
            std::atomic<bool> recvComplete{false};
            std::atomic<bool> sendDone{false};
            std::atomic<bool> sendSucceeded{false};
            std::mutex failMu;
            std::wstring failMsg;

            LocalSendCore::ServerConfig cfg;
            cfg.preferredPort = basePort;
            cfg.encryption = true;
            cfg.quickSave = true;
            cfg.saveFolder = saveDir;
            cfg.cert = cert.CertContext();
            cfg.getSelfInfo = [&]() {
                LocalSendCore::PeerInfo p = MakeTestPeer("CancelRecv", cert.Fingerprint(), basePort);
                p.protocol = "https";
                return p;
            };

            const std::wstring partPath = saveDir + L"\\large.bin.localsend.part";
            LocalSendCore::ServerCallbacks srvCb;
            srvCb.onReceiveProgress = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                          const std::wstring&, int, int, uint64_t done, uint64_t total, double) {
                if (done < total) {
                    sawPart.store(true);
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
                    while (!cancelSent.load() && std::chrono::steady_clock::now() < deadline) {
                        Sleep(10);
                    }
                }
            };
            srvCb.onReceiveComplete = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                          const std::vector<std::wstring>&, const std::wstring&) {
                recvComplete.store(true);
            };

            LocalSendCore::HttpServer server;
            CHECK(server.Start(cfg, srvCb));
            const uint16_t port = server.BoundPort();

            const std::wstring bigSrc = srcDir + L"\\large.bin";
            constexpr size_t kLargeBytes = 16 * 1024 * 1024;
            CHECK(WritePatternFile(bigSrc, kLargeBytes, 42));

            LocalSendCore::FileEntry entry;
            entry.id = "big1";
            entry.fileName = "large.bin";
            entry.fileType = "application/octet-stream";
            entry.size = kLargeBytes;
            entry.sourcePath = bigSrc;

            LocalSendCore::PeerInfo target = MakeTestPeer("CancelRecv", cert.Fingerprint(), port);
            target.ip = "127.0.0.1";
            target.protocol = "https";

            LocalSendCore::SendClient client;
            LocalSendCore::SendCallbacks sendCb;
            sendCb.onSuccess = [&](const std::wstring&) {
                sendSucceeded.store(true);
                sendDone.store(true);
            };
            sendCb.onFailure = [&](const std::wstring& reason) {
                {
                    std::lock_guard<std::mutex> lock(failMu);
                    failMsg = reason;
                }
                sendDone.store(true);
            };

            CHECK(client.StartSend(self, target, {entry}, "", std::move(sendCb)));
            const auto waitPartDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
            while (std::chrono::steady_clock::now() < waitPartDeadline) {
                if (GetFileAttributesW(partPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    sawPart.store(true);
                    break;
                }
                if (sawPart.load()) break;
                SwitchToThread();
            }
            CHECK(sawPart.load());
            CHECK(GetFileAttributesW(partPath.c_str()) != INVALID_FILE_ATTRIBUTES);

            const auto cancelStart = std::chrono::steady_clock::now();
            client.Cancel();
            cancelSent.store(true);

            CHECK(WaitUntil([&]() { return sendDone.load() && !client.IsSending(); }, 3000));
            const auto cancelElapsedMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - cancelStart)
                    .count();
            CHECK(cancelElapsedMs < 3000);
            CHECK(!sendSucceeded.load());
            CHECK(!recvComplete.load());
            {
                std::lock_guard<std::mutex> lock(failMu);
                CHECK(failMsg == L"Transfer cancelled.");
            }
            CHECK(WaitForFileDeleted(partPath, 3000));
            CHECK(WaitUntil([&]() { return !server.HasActiveSession(); }, 3000));
            CHECK(GetFileAttributesW((saveDir + L"\\large.bin").c_str()) == INVALID_FILE_ATTRIBUTES);

            server.Stop();
        }

        // Part C: Cancelling HTTPS PIN send during pre-flight/prepare never reports a cert failure
        {
            LocalSendCore::ServerConfig cfg;
            cfg.preferredPort = basePort;
            cfg.encryption = true;
            cfg.quickSave = false;
            cfg.pin = "1234";
            cfg.saveFolder = saveDir;
            cfg.cert = cert.CertContext();
            cfg.getSelfInfo = [&]() {
                LocalSendCore::PeerInfo p = MakeTestPeer("PinCancelRecv", cert.Fingerprint(), basePort);
                p.protocol = "https";
                return p;
            };
            LocalSendCore::ServerCallbacks srvCb;
            srvCb.onIncomingPrompt = [&](const std::string&, const LocalSendCore::PeerInfo&,
                                         const std::vector<LocalSendCore::FileEntry>&) {};
            LocalSendCore::HttpServer server;
            CHECK(server.Start(cfg, srvCb));
            const uint16_t port = server.BoundPort();

            LocalSendCore::PeerInfo target = MakeTestPeer("PinCancelRecv", cert.Fingerprint(), port);
            target.ip = "127.0.0.1";
            target.protocol = "https";

            LocalSendCore::FileEntry msg;
            msg.id = "m1";
            msg.fileName = "m.txt";
            msg.fileType = "text/plain";
            msg.preview = "cancel-me";
            msg.size = msg.preview.size();
            msg.isText = true;

            for (int iter = 0; iter < 10; ++iter) {
                std::atomic<bool> done{false};
                std::atomic<bool> sawCertError{false};
                LocalSendCore::SendClient client;
                LocalSendCore::SendCallbacks cb;
                cb.onSuccess = [&](const std::wstring&) { done.store(true); };
                cb.onPinRequired = [&]() { done.store(true); };
                cb.onFailure = [&](const std::wstring& reason) {
                    const std::string lower = LocalSendCore::detail::ToLowerAscii(LocalSendCore::ToUtf8(reason));
                    if (lower.find("cert") != std::string::npos) {
                        sawCertError.store(true);
                    }
                    done.store(true);
                };
                CHECK(client.StartSend(self, target, {msg}, "1234", std::move(cb)));
                if (iter > 0) Sleep(DWORD(iter));
                client.Cancel();
                CHECK(WaitUntil([&]() { return done.load() && !client.IsSending(); }, 3000));
                CHECK(!sawCertError.load());
                server.CancelActiveSession();
            }
            server.Stop();
        }

        cert.Shutdown();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(certDir);
    RemoveDirRecursive(srcDir);
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestPostRegisterPinnedResponseFingerprint() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(46200, 12);
    std::wstring certDir = MakeTempDir(L"reg_pin_fp");
    if (basePort == 0 || certDir.empty()) {
        RemoveDirRecursive(certDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(certDir, true) && cert.CertContext() != nullptr);

        const std::string spoofFp =
            "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee";
        std::atomic<bool> returnSpoof{true};

        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = true;
        cfg.cert = cert.CertContext();
        cfg.getSelfInfo = [&]() {
            LocalSendCore::PeerInfo p = MakeTestPeer(
                "RegPeer", returnSpoof.load() ? spoofFp : cert.Fingerprint(), basePort);
            p.protocol = "https";
            return p;
        };

        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, {}));
        const uint16_t port = server.BoundPort();

        const std::string reqBody = LocalSendCore::BuildAnnouncementJson(
            MakeTestPeer("Caller", "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", 53317),
            true);

        // 1. Pinned to real TLS cert, but server claims spoofed fingerprint in JSON -> CertMismatch
        LocalSendCore::PeerInfo outPeer;
        outPeer.alias = "untouched";
        const auto badRes = LocalSendCore::detail::PostRegisterRequest(
            "127.0.0.1", port, true, cert.Fingerprint(), reqBody, 3000, 3000, &outPeer);
        CHECK(badRes == LocalSendCore::detail::RegisterResult::CertMismatch);
        CHECK(outPeer.alias == "untouched");

        // 2. Same cert, server reports matching fingerprint (uppercase pin) -> Ok
        returnSpoof.store(false);
        std::string upperPin = cert.Fingerprint();
        for (char& c : upperPin) {
            if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        }
        const auto okRes = LocalSendCore::detail::PostRegisterRequest(
            "127.0.0.1", port, true, upperPin, reqBody, 3000, 3000, &outPeer);
        CHECK(okRes == LocalSendCore::detail::RegisterResult::Ok);
        CHECK(outPeer.alias == "RegPeer");
        CHECK(outPeer.fingerprint == cert.Fingerprint());

        server.Stop();
        cert.Shutdown();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(certDir);
    WSACleanup();
    return ok;
}

bool TestDiscoveryForceSubnetScan() {
    using LocalSendCore::detail::ShouldRunSubnetScan;
    CHECK(ShouldRunSubnetScan(true, true, true));
    CHECK(ShouldRunSubnetScan(true, false, true));
    CHECK(ShouldRunSubnetScan(true, true, false));
    CHECK(ShouldRunSubnetScan(false, false, true));
    CHECK(ShouldRunSubnetScan(false, false, false));
    CHECK(ShouldRunSubnetScan(false, true, false));
    CHECK(!ShouldRunSubnetScan(false, true, true));

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    auto checkImpl = [&]() -> bool {
        const std::string selfFp = "1010101010101010101010101010101010101010101010101010101010101010";
        const std::string cachedFp = "2020202020202020202020202020202020202020202020202020202020202020";
        const std::string newPeerFp = "3030303030303030303030303030303030303030303030303030303030303030";

        SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(listenSock != INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        CHECK(bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        CHECK(listen(listenSock, 8) == 0);
        int addrLen = sizeof(addr);
        CHECK(getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
        const uint16_t port = ntohs(addr.sin_port);

        std::atomic<bool> stopSrv{false};
        std::atomic<int> regCount{0};
        std::mutex annMu;
        std::vector<bool> sawAnnounce;
        const std::string replyJson = LocalSendCore::BuildAnnouncementJson(
            MakeTestPeer("NewlyOpened", newPeerFp, port), false);

        std::thread srv([&]() {
            while (!stopSrv.load(std::memory_order_acquire)) {
                fd_set fds{};
                FD_ZERO(&fds);
                FD_SET(listenSock, &fds);
                timeval tv{0, 50000};
                if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                SOCKET cs = accept(listenSock, nullptr, nullptr);
                if (cs == INVALID_SOCKET) continue;

                std::string req;
                char buf[4096];
                DWORD recvTimeout = 500;
                setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO,
                           reinterpret_cast<const char*>(&recvTimeout), sizeof(recvTimeout));
                size_t headerEnd = std::string::npos;
                size_t contentLen = 0;
                bool isTls = false;
                for (;;) {
                    const int n = recv(cs, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    if (req.empty() && static_cast<uint8_t>(buf[0]) == 0x16) {
                        isTls = true;
                        break;
                    }
                    req.append(buf, static_cast<size_t>(n));
                    if (headerEnd == std::string::npos) {
                        headerEnd = req.find("\r\n\r\n");
                        if (headerEnd != std::string::npos) {
                            LocalSendCore::HttpRequestHead head;
                            if (LocalSendCore::ParseHttpRequestHead(req.substr(0, headerEnd + 4), &head) &&
                                head.hasContentLength) {
                                contentLen = static_cast<size_t>(head.contentLength);
                            }
                        }
                    }
                    if (headerEnd != std::string::npos && req.size() >= headerEnd + 4 + contentLen) {
                        break;
                    }
                }
                if (!isTls && headerEnd != std::string::npos) {
                    const std::string body = req.substr(headerEnd + 4, contentLen);
                    LocalSendCore::PeerInfo caller;
                    bool ann = false;
                    if (LocalSendCore::ParseAnnouncementJson(body, &caller, &ann)) {
                        std::lock_guard<std::mutex> lock(annMu);
                        sawAnnounce.push_back(ann);
                        ++regCount;
                    }
                    const std::string resp =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: " + std::to_string(replyJson.size()) + "\r\n"
                        "Connection: close\r\n\r\n" + replyJson;
                    SendRawAll(cs, resp);
                } else if (isTls) {
                    const std::string badResp = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    SendRawAll(cs, badResp);
                }
                closesocket(cs);
            }
        });
        struct SrvGuard {
            std::atomic<bool>& stop;
            std::thread& t;
            SOCKET sock;
            ~SrvGuard() {
                stop.store(true, std::memory_order_release);
                if (t.joinable()) t.join();
                if (sock != INVALID_SOCKET) closesocket(sock);
            }
        } srvGuard{stopSrv, srv, listenSock};

        auto hasPeerFp = [](const std::vector<LocalSendCore::PeerInfo>& list, const std::string& fp) {
            for (const auto& p : list) {
                if (p.fingerprint == fp) return true;
            }
            return false;
        };

        // Case 1 & 2: receiveEnabled = true with cached peer
        {
            LocalSendCore::DiscoveryConfig cfg;
            cfg.receiveEnabled = true;
            cfg.preferredPort = port;
            cfg.getSelfInfo = [&]() { return MakeTestPeer("SelfRecv", selfFp, port); };
            cfg.scanTargetsOverride = []() { return std::vector<std::string>{"127.0.0.1"}; };

            LocalSendCore::DiscoveryService disc;
            CHECK(disc.Start(cfg));
            LocalSendCore::PeerInfo cached = MakeTestPeer("Cached", cachedFp, 53317);
            cached.ip = "192.168.1.50";
            disc.RecordPeer(cached);

            // Non-forced refresh skips subnet scan when a peer is cached.
            disc.RefreshWithSubnetScan(false);
            Sleep(1850);
            CHECK(regCount.load() == 0);
            CHECK(!hasPeerFp(disc.Peers(), newPeerFp));

            // Forced refresh bypasses cached-peer early exit and discovers new peer immediately.
            disc.RefreshWithSubnetScan(true);
            CHECK(WaitUntil([&]() { return regCount.load() == 1; }, 3000));
            CHECK(WaitUntil([&]() { return hasPeerFp(disc.Peers(), newPeerFp); }, 3000));
            {
                std::lock_guard<std::mutex> lock(annMu);
                CHECK(sawAnnounce.size() == 1 && sawAnnounce[0] == true);
            }
            disc.Stop();
        }

        // Case 3: send-only mode (receiveEnabled = false) scans even with cached peer and sends announce=false
        {
            regCount.store(0);
            {
                std::lock_guard<std::mutex> lock(annMu);
                sawAnnounce.clear();
            }
            LocalSendCore::DiscoveryConfig cfg;
            cfg.receiveEnabled = false;
            cfg.preferredPort = port;
            cfg.getSelfInfo = [&]() { return MakeTestPeer("SelfSendOnly", selfFp, 0); };
            cfg.scanTargetsOverride = []() { return std::vector<std::string>{"127.0.0.1"}; };

            LocalSendCore::DiscoveryService disc;
            CHECK(disc.Start(cfg));
            LocalSendCore::PeerInfo cached = MakeTestPeer("Cached", cachedFp, 53317);
            cached.ip = "192.168.1.50";
            disc.RecordPeer(cached);

            const auto start = std::chrono::steady_clock::now();
            disc.RefreshWithSubnetScan(false);
            CHECK(WaitUntil([&]() { return regCount.load() == 1; }, 3000));
            CHECK(WaitUntil([&]() { return hasPeerFp(disc.Peers(), newPeerFp); }, 3000));
            const auto elapsedMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start)
                    .count();
            CHECK(elapsedMs < 1200);
            {
                std::lock_guard<std::mutex> lock(annMu);
                CHECK(sawAnnounce.size() == 1 && sawAnnounce[0] == false);
            }
            disc.Stop();
        }

        return true;
    };

    const bool ok = checkImpl();
    WSACleanup();
    return ok;
}

bool TestSchannelPerCallTimeoutOverride() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    std::wstring tempDir = MakeTempDir(L"tls_timeout");
    if (tempDir.empty()) {
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(tempDir, true) && cert.CertContext() != nullptr);

        SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(listenSock != INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        CHECK(bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        CHECK(listen(listenSock, 1) == 0);
        int addrLen = sizeof(addr);
        CHECK(getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
        const uint16_t port = ntohs(addr.sin_port);

        std::atomic<bool> handshakeDone{false};
        std::atomic<int> readResult{0};
        std::atomic<long long> readElapsedMs{0};
        std::atomic<bool> writeOk{false};

        std::thread srv([&]() {
            SOCKET cs = accept(listenSock, nullptr, nullptr);
            if (cs == INVALID_SOCKET) return;
            LocalSendCore::SchannelSession tls;
            // Handshake uses 5000ms default timeout; Read below overrides to 150ms.
            if (!tls.AcceptHandshake(cs, cert.CertContext(), 5000)) {
                closesocket(cs);
                return;
            }
            handshakeDone.store(true);
            // First consume the HTTP request headers sent by WinHttpSendRequest.
            uint8_t buf[1024];
            std::string req;
            while (req.find("\r\n\r\n") == std::string::npos) {
                const int hn = tls.Read(buf, static_cast<int>(sizeof(buf)), 2000);
                if (hn <= 0) {
                    tls.Shutdown();
                    closesocket(cs);
                    return;
                }
                req.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(hn));
            }
            // Now client withholds the 10-byte body: Read must time out in ~150ms, not 5000ms.
            const auto t0 = std::chrono::steady_clock::now();
            const int r = tls.Read(buf, static_cast<int>(sizeof(buf)), 150);
            readElapsedMs.store(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - t0)
                                    .count());
            readResult.store(r);
            const char resp[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok";
            writeOk.store(tls.WriteAll(reinterpret_cast<const uint8_t*>(resp), sizeof(resp) - 1, 500));
            tls.Shutdown();
            closesocket(cs);
        });

        HINTERNET hSession = WinHttpOpen(L"LocalSendTest/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        HINTERNET hConnect = hSession ? WinHttpConnect(hSession, L"127.0.0.1", port, 0) : nullptr;
        HINTERNET hRequest = hConnect ? WinHttpOpenRequest(hConnect, L"POST", L"/slow",
                                                           nullptr, WINHTTP_NO_REFERER,
                                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                           WINHTTP_FLAG_SECURE) : nullptr;
        CHECK(hRequest != nullptr);
        WinHttpSetTimeouts(hRequest, 3000, 3000, 3000, 3000);
        DWORD secFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                         SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));

        // Send headers with dwOptionalLength = 0 and total = 10, then hold silent so server Read times out.
        const bool sent = WinHttpSendRequest(hRequest, L"Connection: close\r\n", DWORD(-1),
                                             WINHTTP_NO_REQUEST_DATA, 0, 10, 0) != FALSE;
        CHECK(sent);
        CHECK(WaitUntil([&]() { return handshakeDone.load(); }, 3000));
        // Wait for server Read(..., 150) to return before closing client handle.
        srv.join();
        closesocket(listenSock);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        cert.Shutdown();

        CHECK(readResult.load() < 0);
        CHECK(readElapsedMs.load() < 1200);
        CHECK(writeOk.load());
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(tempDir);
    WSACleanup();
    return ok;
}

bool TestSchannelClientLoopbackAndPinning() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t basePort = FindUnusedPortRange(46300, 12);
    std::wstring certDir = MakeTempDir(L"sch_client_cert");
    std::wstring srcDir = MakeTempDir(L"sch_client_src");
    std::wstring saveDir = MakeTempDir(L"sch_client_save");
    if (basePort == 0 || certDir.empty() || srcDir.empty() || saveDir.empty()) {
        RemoveDirRecursive(certDir);
        RemoveDirRecursive(srcDir);
        RemoveDirRecursive(saveDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(certDir, true) && cert.CertContext() != nullptr);
        const std::string expectedLower = LocalSendCore::detail::ToLowerAscii(cert.Fingerprint());

        // 1. Live loopback SchannelClientSession handshake against HTTPS HttpServer
        LocalSendCore::ServerConfig cfg;
        cfg.preferredPort = basePort;
        cfg.encryption = true;
        cfg.quickSave = true;
        cfg.saveFolder = saveDir;
        cfg.cert = cert.CertContext();
        cfg.getSelfInfo = [&]() {
            LocalSendCore::PeerInfo p = MakeTestPeer("SchannelPeer", cert.Fingerprint(), basePort);
            p.protocol = "https";
            return p;
        };
        LocalSendCore::HttpServer server;
        CHECK(server.Start(cfg, {}));
        const uint16_t serverPort = server.BoundPort();

        {
            int wsaErr = 0;
            SOCKET sock = LocalSendCore::detail::ConnectTcpWithTimeout(
                "127.0.0.1", serverPort, 3000, nullptr, &wsaErr);
            CHECK(sock != INVALID_SOCKET);

            LocalSendCore::SchannelClientSession clientTls;
            CHECK(clientTls.ConnectAndHandshake(sock, 5000));
            CHECK(LocalSendCore::detail::ToLowerAscii(clientTls.PeerFingerprintHex()) == expectedLower);

            const std::string regBody = LocalSendCore::BuildAnnouncementJson(
                MakeTestPeer("RawClient", "1212121212121212121212121212121212121212121212121212121212121212", 53317),
                false);
            const std::string httpReq =
                "POST /api/localsend/v2/register HTTP/1.1\r\n"
                "Host: 127.0.0.1:" + std::to_string(serverPort) + "\r\n"
                "Content-Type: application/json\r\n"
                "Content-Length: " + std::to_string(regBody.size()) + "\r\n"
                "Connection: close\r\n\r\n" + regBody;
            CHECK(clientTls.WriteAll(reinterpret_cast<const uint8_t*>(httpReq.data()), httpReq.size(), 3000));

            std::string rawResp;
            uint8_t buf[512];
            for (;;) {
                const int n = clientTls.Read(buf, static_cast<int>(sizeof(buf)), 3000);
                if (n <= 0) break;
                rawResp.append(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
            }
            clientTls.Shutdown();
            closesocket(sock);
            CHECK(rawResp.find("HTTP/1.1 200 OK") == 0);
            CHECK(rawResp.find("SchannelPeer") != std::string::npos);
        }

        // 2. Sending a 128 KB payload over SendClient (SchannelClientSession) matches byte-for-byte
        {
            const std::wstring src128 = srcDir + L"\\payload128k.bin";
            constexpr size_t kSize128 = 128 * 1024;
            CHECK(WritePatternFile(src128, kSize128, 73));

            LocalSendCore::FileEntry entry;
            entry.id = "p128";
            entry.fileName = "payload128k.bin";
            entry.fileType = "application/octet-stream";
            entry.size = kSize128;
            entry.sourcePath = src128;

            LocalSendCore::PeerInfo self = MakeTestPeer(
                "Sender128", "3434343434343434343434343434343434343434343434343434343434343434", 53317);
            self.protocol = "https";
            LocalSendCore::PeerInfo target = MakeTestPeer("SchannelPeer", cert.Fingerprint(), serverPort);
            target.ip = "127.0.0.1";
            target.protocol = "https";

            std::atomic<bool> done{false};
            std::atomic<bool> ok{false};
            LocalSendCore::SendClient sendClient;
            LocalSendCore::SendCallbacks cb;
            cb.onSuccess = [&](const std::wstring&) {
                ok.store(true);
                done.store(true);
            };
            cb.onFailure = [&](const std::wstring&) { done.store(true); };
            cb.onPinRequired = [&]() { done.store(true); };

            CHECK(sendClient.StartSend(self, target, {entry}, "", std::move(cb)));
            CHECK(WaitUntil([&]() { return done.load() && !sendClient.IsSending(); }, 10000));
            CHECK(ok.load());
            CHECK(FilesEqualByteForByte(src128, saveDir + L"\\payload128k.bin"));
        }

        // 2b. Fragmented TLS handshake relay (splits server->client bytes into 17-byte chunks)
        {
            SOCKET proxyListen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            CHECK(proxyListen != INVALID_SOCKET);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            CHECK(bind(proxyListen, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            CHECK(listen(proxyListen, 1) == 0);
            int addrLen = sizeof(addr);
            CHECK(getsockname(proxyListen, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
            const uint16_t proxyPort = ntohs(addr.sin_port);

            std::atomic<bool> proxyDone{false};
            std::thread proxy([&]() {
                SOCKET cs = accept(proxyListen, nullptr, nullptr);
                if (cs == INVALID_SOCKET) return;
                int upstreamErr = 0;
                SOCKET us = LocalSendCore::detail::ConnectTcpWithTimeout(
                    "127.0.0.1", serverPort, 3000, nullptr, &upstreamErr);
                if (us == INVALID_SOCKET) {
                    closesocket(cs);
                    return;
                }
                std::atomic<bool> stopRelay{false};
                std::thread c2s([&]() {
                    char b[2048];
                    for (;;) {
                        const int n = recv(cs, b, sizeof(b), 0);
                        if (n <= 0) break;
                        if (send(us, b, n, 0) <= 0) break;
                    }
                    shutdown(us, SD_SEND);
                    stopRelay.store(true);
                });
                std::thread s2c([&]() {
                    char b[2048];
                    for (;;) {
                        const int n = recv(us, b, sizeof(b), 0);
                        if (n <= 0) break;
                        int off = 0;
                        while (off < n) {
                            const int chunk = std::min(17, n - off);
                            if (send(cs, b + off, chunk, 0) <= 0) {
                                off = n;
                                break;
                            }
                            off += chunk;
                            Sleep(1);
                        }
                    }
                    shutdown(cs, SD_SEND);
                });
                c2s.join();
                s2c.join();
                closesocket(us);
                closesocket(cs);
                proxyDone.store(true);
            });

            LocalSendCore::detail::OutboundHttpRequest req;
            req.ip = "127.0.0.1";
            req.port = proxyPort;
            req.useHttps = true;
            req.expectedFingerprint = cert.Fingerprint();
            req.method = "POST";
            req.path = "/api/localsend/v2/register";
            req.headers.emplace_back("Content-Type", "application/json");
            req.hasBody = true;
            req.inlineBody = LocalSendCore::BuildAnnouncementJson(
                MakeTestPeer("FragClient", "5656565656565656565656565656565656565656565656565656565656565656", 53317),
                false);
            req.contentLength = req.inlineBody.size();
            req.connectTimeoutMs = 5000;
            req.ioTimeoutMs = 5000;

            const auto res = LocalSendCore::detail::ExecuteOutboundHttp(req);
            closesocket(proxyListen);
            proxy.join();
            CHECK(res.error == LocalSendCore::OutboundHttpError::None);
            CHECK(res.response.statusCode == 200);
            CHECK(LocalSendCore::detail::ToLowerAscii(res.peerFingerprintHex) == expectedLower);
        }

        server.Stop();

        // 3. Mismatched-cert raw TLS server with non-empty PIN delivers ZERO decrypted app bytes
        {
            SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            CHECK(listenSock != INVALID_SOCKET);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            CHECK(bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            CHECK(listen(listenSock, 2) == 0);
            int addrLen = sizeof(addr);
            CHECK(getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
            const uint16_t rawPort = ntohs(addr.sin_port);

            std::string badFp = expectedLower;
            badFp[0] = (badFp[0] == '0') ? '1' : '0';

            for (int mode = 0; mode < 2; ++mode) {
                std::atomic<size_t> totalPlainBytes{0};
                std::atomic<bool> sawConn{false};
                std::thread rawSrv([&]() {
                    SOCKET cs = accept(listenSock, nullptr, nullptr);
                    if (cs == INVALID_SOCKET) return;
                    sawConn.store(true);
                    LocalSendCore::SchannelSession tls;
                    if (tls.AcceptHandshake(cs, cert.CertContext(), 5000)) {
                        uint8_t buf[4096];
                        for (;;) {
                            const int n = tls.Read(buf, static_cast<int>(sizeof(buf)), 2000);
                            if (n <= 0) break;
                            totalPlainBytes.fetch_add(static_cast<size_t>(n));
                        }
                        tls.Shutdown();
                    }
                    closesocket(cs);
                });

                if (mode == 0) {
                    LocalSendCore::detail::OutboundHttpRequest req;
                    req.ip = "127.0.0.1";
                    req.port = rawPort;
                    req.useHttps = true;
                    req.expectedFingerprint = badFp;
                    req.method = "POST";
                    req.path = "/api/localsend/v2/prepare-upload?pin=SECRET_PIN_9876";
                    req.hasBody = true;
                    req.inlineBody = "{\"secret\":\"DO_NOT_SEND\"}";
                    req.contentLength = req.inlineBody.size();
                    req.connectTimeoutMs = 3000;
                    req.ioTimeoutMs = 3000;

                    const auto res = LocalSendCore::detail::ExecuteOutboundHttp(req);
                    rawSrv.join();
                    CHECK(sawConn.load());
                    CHECK(res.error == LocalSendCore::OutboundHttpError::CertPinMismatch);
                    CHECK(totalPlainBytes.load() == 0);
                } else {
                    LocalSendCore::PeerInfo self = MakeTestPeer(
                        "PinSender", "7878787878787878787878787878787878787878787878787878787878787878", 53317);
                    self.protocol = "https";
                    LocalSendCore::PeerInfo target = MakeTestPeer("BadPinPeer", badFp, rawPort);
                    target.ip = "127.0.0.1";
                    target.protocol = "https";

                    LocalSendCore::FileEntry entry;
                    entry.id = "txt1";
                    entry.fileName = "secret.txt";
                    entry.fileType = "text/plain";
                    entry.preview = "DO_NOT_LEAK_TEXT";
                    entry.size = entry.preview.size();
                    entry.isText = true;

                    std::atomic<bool> done{false};
                    std::atomic<bool> failed{false};
                    std::wstring reason;
                    std::mutex rMu;
                    LocalSendCore::SendClient sendClient;
                    LocalSendCore::SendCallbacks cb;
                    cb.onFailure = [&](const std::wstring& msg) {
                        {
                            std::lock_guard<std::mutex> lock(rMu);
                            reason = msg;
                        }
                        failed.store(true);
                        done.store(true);
                    };
                    cb.onSuccess = [&](const std::wstring&) { done.store(true); };
                    cb.onPinRequired = [&]() { done.store(true); };

                    CHECK(sendClient.StartSend(self, target, {entry}, "SECRET_PIN_9876", std::move(cb)));
                    CHECK(WaitUntil([&]() { return done.load() && !sendClient.IsSending(); }, 5000));
                    rawSrv.join();
                    CHECK(sawConn.load());
                    CHECK(failed.load());
                    CHECK(totalPlainBytes.load() == 0);
                    std::lock_guard<std::mutex> lock(rMu);
                    const std::string lower = LocalSendCore::detail::ToLowerAscii(LocalSendCore::ToUtf8(reason));
                    CHECK(lower.find("cert") != std::string::npos);
                }
            }
            closesocket(listenSock);
        }

        // 4. Closed loopback port -> ConnectRefused with "Connection refused" & "10061",
        //    plus timeout & TLS failure formatting checks
        {
            SOCKET tmp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            CHECK(tmp != INVALID_SOCKET);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            CHECK(bind(tmp, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            int addrLen = sizeof(addr);
            CHECK(getsockname(tmp, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
            const uint16_t closedPort = ntohs(addr.sin_port);
            closesocket(tmp);

            LocalSendCore::detail::OutboundHttpRequest req;
            req.ip = "127.0.0.1";
            req.port = closedPort;
            req.useHttps = true;
            req.method = "POST";
            req.path = "/api/localsend/v2/prepare-upload";
            req.connectTimeoutMs = 5000;
            req.ioTimeoutMs = 2000;
            const auto refusedRes = LocalSendCore::detail::ExecuteOutboundHttp(req);
            CHECK(refusedRes.error == LocalSendCore::OutboundHttpError::ConnectRefused);
            CHECK(refusedRes.wsaError == WSAECONNREFUSED);
            const std::wstring refusedMsg = LocalSendCore::FormatOutboundHttpError(refusedRes);
            CHECK(refusedMsg.find(L"Connection refused") != std::wstring::npos);
            CHECK(refusedMsg.find(L"10061") != std::wstring::npos);

            LocalSendCore::OutboundHttpResult timeoutRes;
            timeoutRes.error = LocalSendCore::OutboundHttpError::ConnectTimeout;
            timeoutRes.wsaError = WSAETIMEDOUT;
            const std::wstring timeoutMsg = LocalSendCore::FormatOutboundHttpError(timeoutRes);
            CHECK(timeoutMsg.find(L"timed out") != std::wstring::npos);

            // Live non-TLS server triggers TlsHandshakeFailed with hex SECURITY_STATUS
            SOCKET plainListen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            CHECK(plainListen != INVALID_SOCKET);
            addr.sin_port = 0;
            CHECK(bind(plainListen, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
            CHECK(listen(plainListen, 1) == 0);
            addrLen = sizeof(addr);
            CHECK(getsockname(plainListen, reinterpret_cast<sockaddr*>(&addr), &addrLen) == 0);
            const uint16_t plainPort = ntohs(addr.sin_port);
            std::thread plainSrv([&]() {
                SOCKET cs = accept(plainListen, nullptr, nullptr);
                if (cs == INVALID_SOCKET) return;
                char tmpBuf[256];
                recv(cs, tmpBuf, sizeof(tmpBuf), 0);
                const char bad[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                SendRawAll(cs, bad);
                closesocket(cs);
            });
            req.port = plainPort;
            req.useHttps = true;
            const auto tlsFailRes = LocalSendCore::detail::ExecuteOutboundHttp(req);
            closesocket(plainListen);
            plainSrv.join();
            CHECK(tlsFailRes.error == LocalSendCore::OutboundHttpError::TlsHandshakeFailed);
            const std::wstring tlsFailMsg = LocalSendCore::FormatOutboundHttpError(tlsFailRes);
            CHECK(tlsFailMsg.find(L"0x") != std::wstring::npos);
        }

        // 5. Fragmented HTTP/1.1 responses: 100 Continue + chunked, Content-Length, EOF close
        {
            auto makeFragmentedStream = [](const std::string& wire, size_t step) {
                auto pos = std::make_shared<size_t>(0);
                LocalSendCore::detail::OutboundStream s;
                s.read = [wire, step, pos](uint8_t* out, int maxBytes, int) -> int {
                    if (*pos >= wire.size()) return 0;
                    const size_t avail = wire.size() - *pos;
                    const size_t take = std::min({avail, step, static_cast<size_t>(maxBytes)});
                    memcpy(out, wire.data() + *pos, take);
                    *pos += take;
                    return static_cast<int>(take);
                };
                s.writeAll = [](const uint8_t*, size_t, int) -> bool { return true; };
                return s;
            };

            // 100 Continue + Transfer-Encoding: chunked (2-byte fragments)
            {
                const std::string wire =
                    "HTTP/1.1 100 Continue\r\n\r\n"
                    "HTTP/1.1 200 OK\r\n"
                    "Transfer-Encoding: chunked\r\n"
                    "Content-Type: application/json\r\n\r\n"
                    "5\r\nHello\r\n"
                    "7;ext=1\r\n World!\r\n"
                    "0\r\n\r\n";
                auto stream = makeFragmentedStream(wire, 2);
                LocalSendCore::OutboundHttpResponse resp;
                LocalSendCore::OutboundHttpError err = LocalSendCore::OutboundHttpError::None;
                CHECK(LocalSendCore::detail::ReadHttpResponse(
                    stream, 2000, LocalSendCore::kMaxPrepareJsonBytes, nullptr, &resp, &err));
                CHECK(err == LocalSendCore::OutboundHttpError::None);
                CHECK(resp.statusCode == 200);
                CHECK(resp.body == "Hello World!");
            }

            // Content-Length (3-byte fragments)
            {
                const std::string wire =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 9\r\n\r\n"
                    "123456789";
                auto stream = makeFragmentedStream(wire, 3);
                LocalSendCore::OutboundHttpResponse resp;
                LocalSendCore::OutboundHttpError err = LocalSendCore::OutboundHttpError::None;
                CHECK(LocalSendCore::detail::ReadHttpResponse(
                    stream, 2000, LocalSendCore::kMaxPrepareJsonBytes, nullptr, &resp, &err));
                CHECK(resp.statusCode == 200);
                CHECK(resp.body == "123456789");
            }

            // Close-delimited EOF body (1-byte fragments)
            {
                const std::string wire =
                    "HTTP/1.0 200 OK\r\n"
                    "Connection: close\r\n\r\n"
                    "eof-body";
                auto stream = makeFragmentedStream(wire, 1);
                LocalSendCore::OutboundHttpResponse resp;
                LocalSendCore::OutboundHttpError err = LocalSendCore::OutboundHttpError::None;
                CHECK(LocalSendCore::detail::ReadHttpResponse(
                    stream, 2000, LocalSendCore::kMaxPrepareJsonBytes, nullptr, &resp, &err));
                CHECK(resp.statusCode == 200);
                CHECK(resp.body == "eof-body");
            }
        }

        cert.Shutdown();
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(certDir);
    RemoveDirRecursive(srcDir);
    RemoveDirRecursive(saveDir);
    WSACleanup();
    return ok;
}

bool TestSchannelClientHandlesServerCertificateRequest() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t port = FindUnusedPortRange(46500, 8);
    std::wstring certDir = MakeTempDir(L"sch_mcert");
    if (port == 0 || certDir.empty()) {
        RemoveDirRecursive(certDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity cert;
        CHECK(cert.Initialize(certDir, true) && cert.CertContext() != nullptr);
        const std::string expectedLower = LocalSendCore::detail::ToLowerAscii(cert.Fingerprint());

        SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(listenSock != INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        BOOL reuse = TRUE;
        setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        if (bind(listenSock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
            listen(listenSock, 1) != 0) {
            closesocket(listenSock);
            return false;
        }

        std::atomic<bool> serverOk{false};
        std::thread serverThread([&]() {
            SOCKET client = accept(listenSock, nullptr, nullptr);
            if (client == INVALID_SOCKET) return;
            u_long nb = 1;
            ioctlsocket(client, FIONBIO, &nb);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);

            PCCERT_CONTEXT certs[1] = {cert.CertContext()};
            SCHANNEL_CRED cred{};
            cred.dwVersion = SCHANNEL_CRED_VERSION;
            cred.cCreds = 1;
            cred.paCred = certs;
            cred.dwFlags = SCH_CRED_NO_SYSTEM_MAPPER;

            CredHandle hCred{};
            TimeStamp expiry{};
            if (AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W),
                                          SECPKG_CRED_INBOUND, nullptr, &cred,
                                          nullptr, nullptr, &hCred, &expiry) != SEC_E_OK) {
                closesocket(client);
                return;
            }

            CtxtHandle hCtx{};
            bool haveCtx = false;
            std::vector<uint8_t> encBuf;
            uint8_t tmp[16384];
            const ULONG ascFlags = ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT |
                                   ASC_REQ_CONFIDENTIALITY | ASC_REQ_EXTENDED_ERROR |
                                   ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM |
                                   ASC_REQ_MUTUAL_AUTH;

            bool hsDone = false;
            bool needRecv = true;
            while (!hsDone) {
                if (needRecv) {
                    const int n = LocalSendCore::detail::RecvSomeRaw(client, tmp, int(sizeof(tmp)), deadline);
                    if (n <= 0) break;
                    encBuf.insert(encBuf.end(), tmp, tmp + n);
                    needRecv = false;
                }
                SecBuffer inBufs[2]{};
                inBufs[0].BufferType = SECBUFFER_TOKEN;
                inBufs[0].cbBuffer = static_cast<ULONG>(encBuf.size());
                inBufs[0].pvBuffer = encBuf.data();
                inBufs[1].BufferType = SECBUFFER_EMPTY;
                SecBufferDesc inDesc{SECBUFFER_VERSION, 2, inBufs};

                SecBuffer outBuf{0, SECBUFFER_TOKEN, nullptr};
                SecBufferDesc outDesc{SECBUFFER_VERSION, 1, &outBuf};
                DWORD outAttrs = 0;
                const SECURITY_STATUS st = AcceptSecurityContext(
                    &hCred, haveCtx ? &hCtx : nullptr, &inDesc, ascFlags, 0,
                    &hCtx, &outDesc, &outAttrs, &expiry);

                if (st == SEC_E_OK || st == SEC_I_CONTINUE_NEEDED ||
                    st == SEC_I_COMPLETE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    haveCtx = true;
                }
                if (outBuf.pvBuffer && outBuf.cbBuffer > 0) {
                    const bool sent = LocalSendCore::detail::SendAllRaw(
                        client, static_cast<const uint8_t*>(outBuf.pvBuffer), outBuf.cbBuffer, deadline);
                    FreeContextBuffer(outBuf.pvBuffer);
                    if (!sent) break;
                } else if (outBuf.pvBuffer) {
                    FreeContextBuffer(outBuf.pvBuffer);
                }
                if (st == SEC_I_COMPLETE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    if (CompleteAuthToken(&hCtx, &outDesc) != SEC_E_OK) break;
                }
                if (st == SEC_E_INCOMPLETE_MESSAGE) {
                    needRecv = true;
                    continue;
                }
                const size_t prevSize = encBuf.size();
                bool hasExtra = false;
                for (int i = 0; i < 2; ++i) {
                    if (inBufs[i].BufferType == SECBUFFER_EXTRA && inBufs[i].cbBuffer > 0 &&
                        inBufs[i].cbBuffer < encBuf.size()) {
                        const size_t extra = inBufs[i].cbBuffer;
                        memmove(encBuf.data(), encBuf.data() + (encBuf.size() - extra), extra);
                        encBuf.resize(extra);
                        hasExtra = true;
                        break;
                    }
                }
                if (!hasExtra) encBuf.clear();
                if (st == SEC_E_OK || st == SEC_I_COMPLETE_NEEDED) {
                    hsDone = true;
                    break;
                }
                if (st == SEC_I_CONTINUE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    needRecv = encBuf.empty() || encBuf.size() == prevSize;
                    continue;
                }
                break;
            }

            if (hsDone) {
                // Read decrypted HTTP request
                std::string req;
                while (req.find("\r\n\r\n") == std::string::npos) {
                    if (!encBuf.empty()) {
                        SecBuffer bufs[4]{};
                        bufs[0] = {static_cast<ULONG>(encBuf.size()), SECBUFFER_DATA, encBuf.data()};
                        bufs[1].BufferType = SECBUFFER_EMPTY;
                        bufs[2].BufferType = SECBUFFER_EMPTY;
                        bufs[3].BufferType = SECBUFFER_EMPTY;
                        SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
                        const SECURITY_STATUS st = DecryptMessage(&hCtx, &desc, 0, nullptr);
                        if (st == SEC_E_OK) {
                            size_t extra = 0;
                            for (int i = 0; i < 4; ++i) {
                                if (bufs[i].BufferType == SECBUFFER_DATA && bufs[i].cbBuffer > 0 && bufs[i].pvBuffer) {
                                    req.append(static_cast<const char*>(bufs[i].pvBuffer), bufs[i].cbBuffer);
                                } else if (bufs[i].BufferType == SECBUFFER_EXTRA && bufs[i].cbBuffer > 0) {
                                    extra = bufs[i].cbBuffer;
                                }
                            }
                            if (extra > 0 && extra < encBuf.size()) {
                                memmove(encBuf.data(), encBuf.data() + (encBuf.size() - extra), extra);
                                encBuf.resize(extra);
                            } else {
                                encBuf.clear();
                            }
                            continue;
                        }
                        if (st != SEC_E_INCOMPLETE_MESSAGE) break;
                    }
                    const int n = LocalSendCore::detail::RecvSomeRaw(client, tmp, int(sizeof(tmp)), deadline);
                    if (n <= 0) break;
                    encBuf.insert(encBuf.end(), tmp, tmp + n);
                }

                SecPkgContext_StreamSizes sizes{};
                if (req.find("/ping") != std::string::npos &&
                    QueryContextAttributesW(&hCtx, SECPKG_ATTR_STREAM_SIZES, &sizes) == SEC_E_OK) {
                    const std::string resp =
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: 11\r\n"
                        "Connection: close\r\n\r\n"
                        "{\"ok\":true}";
                    std::vector<uint8_t> rec(sizes.cbHeader + resp.size() + sizes.cbTrailer);
                    memcpy(rec.data() + sizes.cbHeader, resp.data(), resp.size());
                    SecBuffer bufs[4]{};
                    bufs[0] = {sizes.cbHeader, SECBUFFER_STREAM_HEADER, rec.data()};
                    bufs[1] = {static_cast<ULONG>(resp.size()), SECBUFFER_DATA, rec.data() + sizes.cbHeader};
                    bufs[2] = {sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, rec.data() + sizes.cbHeader + resp.size()};
                    bufs[3].BufferType = SECBUFFER_EMPTY;
                    SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
                    if (EncryptMessage(&hCtx, 0, &desc, 0) == SEC_E_OK) {
                        const size_t wireLen = size_t(bufs[0].cbBuffer) + size_t(bufs[1].cbBuffer) + size_t(bufs[2].cbBuffer);
                        if (LocalSendCore::detail::SendAllRaw(client, rec.data(), wireLen, deadline)) {
                            serverOk.store(true);
                        }
                    }
                }
            }

            if (haveCtx) DeleteSecurityContext(&hCtx);
            FreeCredentialsHandle(&hCred);
            closesocket(client);
        });

        LocalSendCore::detail::OutboundHttpRequest req;
        req.ip = "127.0.0.1";
        req.port = port;
        req.useHttps = true;
        req.expectedFingerprint = cert.Fingerprint();
        req.method = "GET";
        req.path = "/ping";
        req.connectTimeoutMs = 5000;
        req.ioTimeoutMs = 5000;

        const LocalSendCore::OutboundHttpResult res = LocalSendCore::detail::ExecuteOutboundHttp(req);
        serverThread.join();
        closesocket(listenSock);

        CHECK(serverOk.load());
        CHECK(res.error == LocalSendCore::OutboundHttpError::None);
        CHECK(res.response.statusCode == 200);
        CHECK(res.response.body == "{\"ok\":true}");
        CHECK(LocalSendCore::detail::ToLowerAscii(res.peerFingerprintHex) == expectedLower);
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(certDir);
    WSACleanup();
    return ok;
}

bool TestSchannelClientPresentsClientCertForMtls() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    const uint16_t port = FindUnusedPortRange(46520, 8);
    std::wstring serverCertDir = MakeTempDir(L"sch_mtls_srv");
    std::wstring clientCertDir = MakeTempDir(L"sch_mtls_cli");
    if (port == 0 || serverCertDir.empty() || clientCertDir.empty()) {
        RemoveDirRecursive(serverCertDir);
        RemoveDirRecursive(clientCertDir);
        WSACleanup();
        return false;
    }

    auto checkImpl = [&]() -> bool {
        LocalSendCore::CertIdentity serverCert;
        LocalSendCore::CertIdentity clientCert;
        CHECK(serverCert.Initialize(serverCertDir, true) && serverCert.CertContext() != nullptr);
        CHECK(clientCert.Initialize(clientCertDir, true) && clientCert.CertContext() != nullptr);
        const std::string expectedServerLower = LocalSendCore::detail::ToLowerAscii(serverCert.Fingerprint());
        const std::string expectedClientLower = LocalSendCore::detail::ToLowerAscii(clientCert.Fingerprint());
        CHECK(expectedServerLower != expectedClientLower);

        SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(listenSock != INVALID_SOCKET);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        BOOL reuse = TRUE;
        setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        if (bind(listenSock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
            listen(listenSock, 1) != 0) {
            closesocket(listenSock);
            return false;
        }

        std::atomic<bool> serverSawClientCert{false};
        std::atomic<bool> serverOk{false};
        std::thread serverThread([&]() {
            SOCKET client = accept(listenSock, nullptr, nullptr);
            if (client == INVALID_SOCKET) return;
            u_long nb = 1;
            ioctlsocket(client, FIONBIO, &nb);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);

            PCCERT_CONTEXT certs[1] = {serverCert.CertContext()};
            SCHANNEL_CRED cred{};
            cred.dwVersion = SCHANNEL_CRED_VERSION;
            cred.cCreds = 1;
            cred.paCred = certs;
            cred.dwFlags = SCH_CRED_NO_SYSTEM_MAPPER |
                           SCH_CRED_IGNORE_NO_REVOCATION_CHECK |
                           SCH_CRED_IGNORE_REVOCATION_OFFLINE;

            CredHandle hCred{};
            TimeStamp expiry{};
            if (AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W),
                                          SECPKG_CRED_INBOUND, nullptr, &cred,
                                          nullptr, nullptr, &hCred, &expiry) != SEC_E_OK) {
                closesocket(client);
                return;
            }

            CtxtHandle hCtx{};
            bool haveCtx = false;
            std::vector<uint8_t> encBuf;
            uint8_t tmp[16384];
            const ULONG ascFlags = ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT |
                                   ASC_REQ_CONFIDENTIALITY | ASC_REQ_EXTENDED_ERROR |
                                   ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM |
                                   ASC_REQ_MUTUAL_AUTH;

            bool hsDone = false;
            bool needRecv = true;
            while (!hsDone) {
                if (needRecv) {
                    const int n = LocalSendCore::detail::RecvSomeRaw(client, tmp, int(sizeof(tmp)), deadline);
                    if (n <= 0) break;
                    encBuf.insert(encBuf.end(), tmp, tmp + n);
                    needRecv = false;
                }
                SecBuffer inBufs[2]{};
                inBufs[0].BufferType = SECBUFFER_TOKEN;
                inBufs[0].cbBuffer = static_cast<ULONG>(encBuf.size());
                inBufs[0].pvBuffer = encBuf.data();
                inBufs[1].BufferType = SECBUFFER_EMPTY;
                SecBufferDesc inDesc{SECBUFFER_VERSION, 2, inBufs};

                SecBuffer outBuf{0, SECBUFFER_TOKEN, nullptr};
                SecBufferDesc outDesc{SECBUFFER_VERSION, 1, &outBuf};
                DWORD outAttrs = 0;
                const SECURITY_STATUS st = AcceptSecurityContext(
                    &hCred, haveCtx ? &hCtx : nullptr, &inDesc, ascFlags, 0,
                    &hCtx, &outDesc, &outAttrs, &expiry);

                if (st == SEC_E_OK || st == SEC_I_CONTINUE_NEEDED ||
                    st == SEC_I_COMPLETE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    haveCtx = true;
                }
                if (outBuf.pvBuffer && outBuf.cbBuffer > 0) {
                    const bool sent = LocalSendCore::detail::SendAllRaw(
                        client, static_cast<const uint8_t*>(outBuf.pvBuffer), outBuf.cbBuffer, deadline);
                    FreeContextBuffer(outBuf.pvBuffer);
                    if (!sent) break;
                } else if (outBuf.pvBuffer) {
                    FreeContextBuffer(outBuf.pvBuffer);
                }
                if (st == SEC_I_COMPLETE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    if (CompleteAuthToken(&hCtx, &outDesc) != SEC_E_OK) break;
                }
                if (st == SEC_E_INCOMPLETE_MESSAGE) {
                    needRecv = true;
                    continue;
                }
                const size_t prevSize = encBuf.size();
                bool hasExtra = false;
                for (int i = 0; i < 2; ++i) {
                    if (inBufs[i].BufferType == SECBUFFER_EXTRA && inBufs[i].cbBuffer > 0 &&
                        inBufs[i].cbBuffer < encBuf.size()) {
                        const size_t extra = inBufs[i].cbBuffer;
                        memmove(encBuf.data(), encBuf.data() + (encBuf.size() - extra), extra);
                        encBuf.resize(extra);
                        hasExtra = true;
                        break;
                    }
                }
                if (!hasExtra) encBuf.clear();
                if (st == SEC_E_OK || st == SEC_I_COMPLETE_NEEDED) {
                    hsDone = true;
                    break;
                }
                if (st == SEC_I_CONTINUE_NEEDED || st == SEC_I_COMPLETE_AND_CONTINUE) {
                    needRecv = encBuf.empty() || encBuf.size() == prevSize;
                    continue;
                }
                break;
            }

            if (hsDone) {
                PCCERT_CONTEXT peerClientCert = nullptr;
                const SECURITY_STATUS certSt = QueryContextAttributesW(
                    &hCtx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &peerClientCert);
                if (certSt == SEC_E_OK && peerClientCert && peerClientCert->pbCertEncoded &&
                    peerClientCert->cbCertEncoded > 0) {
                    const std::string gotFp = LocalSendCore::detail::ToLowerAscii(
                        LocalSendCore::Sha256Hex(peerClientCert->pbCertEncoded, peerClientCert->cbCertEncoded));
                    if (gotFp == expectedClientLower) {
                        serverSawClientCert.store(true);
                    }
                }
                if (peerClientCert) CertFreeCertificateContext(peerClientCert);

                if (serverSawClientCert.load()) {
                    std::string req;
                    while (req.find("\r\n\r\n") == std::string::npos) {
                        if (!encBuf.empty()) {
                            SecBuffer bufs[4]{};
                            bufs[0] = {static_cast<ULONG>(encBuf.size()), SECBUFFER_DATA, encBuf.data()};
                            bufs[1].BufferType = SECBUFFER_EMPTY;
                            bufs[2].BufferType = SECBUFFER_EMPTY;
                            bufs[3].BufferType = SECBUFFER_EMPTY;
                            SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
                            const SECURITY_STATUS st = DecryptMessage(&hCtx, &desc, 0, nullptr);
                            if (st == SEC_E_OK) {
                                size_t extra = 0;
                                for (int i = 0; i < 4; ++i) {
                                    if (bufs[i].BufferType == SECBUFFER_DATA && bufs[i].cbBuffer > 0 && bufs[i].pvBuffer) {
                                        req.append(static_cast<const char*>(bufs[i].pvBuffer), bufs[i].cbBuffer);
                                    } else if (bufs[i].BufferType == SECBUFFER_EXTRA && bufs[i].cbBuffer > 0) {
                                        extra = bufs[i].cbBuffer;
                                    }
                                }
                                if (extra > 0 && extra < encBuf.size()) {
                                    memmove(encBuf.data(), encBuf.data() + (encBuf.size() - extra), extra);
                                    encBuf.resize(extra);
                                } else {
                                    encBuf.clear();
                                }
                                continue;
                            }
                            if (st != SEC_E_INCOMPLETE_MESSAGE) break;
                        }
                        const int n = LocalSendCore::detail::RecvSomeRaw(client, tmp, int(sizeof(tmp)), deadline);
                        if (n <= 0) break;
                        encBuf.insert(encBuf.end(), tmp, tmp + n);
                    }

                    SecPkgContext_StreamSizes sizes{};
                    if (req.find("/mtls") != std::string::npos &&
                        QueryContextAttributesW(&hCtx, SECPKG_ATTR_STREAM_SIZES, &sizes) == SEC_E_OK) {
                        const std::string resp =
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: application/json\r\n"
                            "Content-Length: 13\r\n"
                            "Connection: close\r\n\r\n"
                            "{\"mtls\":true}";
                        std::vector<uint8_t> rec(sizes.cbHeader + resp.size() + sizes.cbTrailer);
                        memcpy(rec.data() + sizes.cbHeader, resp.data(), resp.size());
                        SecBuffer bufs[4]{};
                        bufs[0] = {sizes.cbHeader, SECBUFFER_STREAM_HEADER, rec.data()};
                        bufs[1] = {static_cast<ULONG>(resp.size()), SECBUFFER_DATA, rec.data() + sizes.cbHeader};
                        bufs[2] = {sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, rec.data() + sizes.cbHeader + resp.size()};
                        bufs[3].BufferType = SECBUFFER_EMPTY;
                        SecBufferDesc desc{SECBUFFER_VERSION, 4, bufs};
                        if (EncryptMessage(&hCtx, 0, &desc, 0) == SEC_E_OK) {
                            const size_t wireLen = size_t(bufs[0].cbBuffer) + size_t(bufs[1].cbBuffer) + size_t(bufs[2].cbBuffer);
                            if (LocalSendCore::detail::SendAllRaw(client, rec.data(), wireLen, deadline)) {
                                serverOk.store(true);
                            }
                        }
                    }
                }
            }

            if (haveCtx) DeleteSecurityContext(&hCtx);
            FreeCredentialsHandle(&hCred);
            closesocket(client);
        });

        LocalSendCore::detail::OutboundHttpRequest req;
        req.ip = "127.0.0.1";
        req.port = port;
        req.useHttps = true;
        req.expectedFingerprint = serverCert.Fingerprint();
        req.clientCert = clientCert.CertContext();
        req.method = "GET";
        req.path = "/mtls";
        req.connectTimeoutMs = 5000;
        req.ioTimeoutMs = 5000;

        const LocalSendCore::OutboundHttpResult res = LocalSendCore::detail::ExecuteOutboundHttp(req);
        serverThread.join();
        closesocket(listenSock);

        CHECK(serverSawClientCert.load());
        CHECK(serverOk.load());
        CHECK(res.error == LocalSendCore::OutboundHttpError::None);
        CHECK(res.response.statusCode == 200);
        CHECK(res.response.body == "{\"mtls\":true}");
        CHECK(LocalSendCore::detail::ToLowerAscii(res.peerFingerprintHex) == expectedServerLower);
        return true;
    };

    const bool ok = checkImpl();
    RemoveDirRecursive(serverCertDir);
    RemoveDirRecursive(clientCertDir);
    WSACleanup();
    return ok;
}

bool TestSelectClipboardPastePayload() {
    // 1. Files take priority over text when both are present.
    {
        const auto sel = LocalSendCore::SelectClipboardPastePayload(
            {L"C:\\temp\\a.txt", L"", L"C:\\temp\\dir"},
            L"hello world");
        CHECK(sel.kind == LocalSendCore::ClipboardPasteKind::Paths);
        CHECK(sel.paths.size() == 2);
        CHECK(sel.paths[0] == L"C:\\temp\\a.txt");
        CHECK(sel.paths[1] == L"C:\\temp\\dir");
        CHECK(sel.trimmedText.empty());
    }
    // 2. All-empty path entries fall back to trimmed plain text.
    {
        const auto sel = LocalSendCore::SelectClipboardPastePayload(
            {L""},
            L"  \t hello world \r\n ");
        CHECK(sel.kind == LocalSendCore::ClipboardPasteKind::Text);
        CHECK(sel.paths.empty());
        CHECK(sel.trimmedText == L"hello world");
    }
    // 3. Empty paths + whitespace-only / empty text -> None.
    {
        const auto sel1 = LocalSendCore::SelectClipboardPastePayload({}, L"   \r\n\t ");
        CHECK(sel1.kind == LocalSendCore::ClipboardPasteKind::None);
        const auto sel2 = LocalSendCore::SelectClipboardPastePayload({}, L"");
        CHECK(sel2.kind == LocalSendCore::ClipboardPasteKind::None);
    }
    return true;
}

bool TestDropZonePasteFilter() {
    constexpr uint32_t kVkV = 0x56;
    constexpr uint32_t kVkC = 0x43;
    constexpr uint32_t kVkControl = 0x11;
    constexpr uint32_t kVkLControl = 0xA2;

    auto makeEv = [&](bool down, uint32_t vk) {
        LocalSendCore::PasteKeyEvent ev;
        ev.isKeyDown = down;
        ev.isSysKey = false;
        ev.vkCode = vk;
        ev.ctrlDown = true;
        ev.altDown = false;
        ev.shiftDown = false;
        ev.winDown = false;
        ev.dropZoneActive = true;
        ev.dropZoneHovered = true;
        return ev;
    };

    // 1. Qualifying Ctrl+V -> TriggerAndSwallow, repeat -> SwallowOnly, V key-up -> SwallowOnly.
    {
        LocalSendCore::DropZonePasteFilter filter;
        CHECK(!filter.IsConsumingV());
        CHECK(filter.Process(makeEv(true, kVkV)) == LocalSendCore::PasteKeyAction::TriggerAndSwallow);
        CHECK(filter.IsConsumingV());
        // Held auto-repeat must NOT trigger a second paste (even after DropZone closes).
        CHECK(filter.Process(makeEv(true, kVkV)) == LocalSendCore::PasteKeyAction::SwallowOnly);
        CHECK(filter.IsConsumingV());
        auto postTransitionRepeat = makeEv(true, kVkV);
        postTransitionRepeat.dropZoneActive = false;
        postTransitionRepeat.dropZoneHovered = false;
        CHECK(filter.Process(postTransitionRepeat) == LocalSendCore::PasteKeyAction::SwallowOnly);
        CHECK(filter.IsConsumingV());
        // Even if DropZone already transitioned to DevicePicker, paired V key-up is swallowed.
        auto vUp = makeEv(false, kVkV);
        vUp.dropZoneActive = false;
        vUp.dropZoneHovered = false;
        CHECK(filter.Process(vUp) == LocalSendCore::PasteKeyAction::SwallowOnly);
        CHECK(!filter.IsConsumingV());
        // Next V key-up is passed through cleanly.
        CHECK(filter.Process(makeEv(false, kVkV)) == LocalSendCore::PasteKeyAction::PassThrough);
    }

    // 2. Ctrl key-up resets state without ever being swallowed.
    {
        LocalSendCore::DropZonePasteFilter filter;
        CHECK(filter.Process(makeEv(true, kVkV)) == LocalSendCore::PasteKeyAction::TriggerAndSwallow);
        CHECK(filter.IsConsumingV());
        CHECK(filter.Process(makeEv(false, kVkLControl)) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(!filter.IsConsumingV());
        CHECK(filter.Process(makeEv(false, kVkControl)) == LocalSendCore::PasteKeyAction::PassThrough);
    }

    // 3. Reject non-qualifying modifiers, WM_SYSKEYDOWN, other keys, unhovered, and inactive.
    {
        LocalSendCore::DropZonePasteFilter filter;
        auto shift = makeEv(true, kVkV); shift.shiftDown = true;
        auto alt = makeEv(true, kVkV); alt.altDown = true;
        auto win = makeEv(true, kVkV); win.winDown = true;
        auto noCtrl = makeEv(true, kVkV); noCtrl.ctrlDown = false;
        auto sys = makeEv(true, kVkV); sys.isSysKey = true;
        auto unhovered = makeEv(true, kVkV); unhovered.dropZoneHovered = false;
        auto inactive = makeEv(true, kVkV); inactive.dropZoneActive = false;
        CHECK(filter.Process(shift) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(alt) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(win) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(noCtrl) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(sys) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(unhovered) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(inactive) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(filter.Process(makeEv(true, kVkC)) == LocalSendCore::PasteKeyAction::PassThrough);
        CHECK(!filter.IsConsumingV());
    }

    // 4. Reset clears active consumption state.
    {
        LocalSendCore::DropZonePasteFilter filter;
        CHECK(filter.Process(makeEv(true, kVkV)) == LocalSendCore::PasteKeyAction::TriggerAndSwallow);
        filter.Reset();
        CHECK(!filter.IsConsumingV());
        CHECK(filter.Process(makeEv(false, kVkV)) == LocalSendCore::PasteKeyAction::PassThrough);
    }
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
    RunTest("Sha256AndRandomHex", TestSha256AndRandomHex);
    RunTest("CertIdentityPersistence", TestCertIdentityPersistence);
    RunTest("SchannelWinHttpLoopback128KB", TestSchannelWinHttpLoopback128KB);
    RunTest("HttpServerPortFallbackAndExhaustion", TestHttpServerPortFallbackAndExhaustion);
    RunTest("HttpServerRegisterAndSmuggling", TestHttpServerRegisterAndSmuggling);
    RunTest("HttpServerPrepareUploadPolicies", TestHttpServerPrepareUploadPolicies);
    RunTest("HttpServerUploadFlows", TestHttpServerUploadFlows);
    RunTest("HttpServerCancelAndDisconnectCleanup", TestHttpServerCancelAndDisconnectCleanup);
    RunTest("HttpServerHttpsSmoke", TestHttpServerHttpsSmoke);
    RunTest("PeerTableUpsertAndPrune", TestPeerTableUpsertAndPrune);
    RunTest("DiscoveryServiceSendOnlyAndMulticastResilience", TestDiscoveryServiceSendOnlyAndMulticastResilience);
    RunTest("SendClientHttpsFlows", TestSendClientHttpsFlows);
    RunTest("SendClientPinMismatchAndCancel", TestSendClientPinMismatchAndCancel);
    RunTest("PostRegisterPinnedResponseFingerprint", TestPostRegisterPinnedResponseFingerprint);
    RunTest("DiscoveryForceSubnetScan", TestDiscoveryForceSubnetScan);
    RunTest("SchannelPerCallTimeoutOverride", TestSchannelPerCallTimeoutOverride);
    RunTest("SchannelClientLoopbackAndPinning", TestSchannelClientLoopbackAndPinning);
    RunTest("SchannelClientHandlesServerCertificateRequest", TestSchannelClientHandlesServerCertificateRequest);
    RunTest("SchannelClientPresentsClientCertForMtls", TestSchannelClientPresentsClientCertForMtls);
    RunTest("SelectClipboardPastePayload", TestSelectClipboardPastePayload);
    RunTest("DropZonePasteFilter", TestDropZonePasteFilter);

    std::cout << g_passed << "/" << (g_passed + g_failed) << " passed\n";
    return g_failed == 0 ? 0 : 1;
}

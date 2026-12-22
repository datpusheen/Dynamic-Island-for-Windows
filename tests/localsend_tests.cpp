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

    std::cout << g_passed << "/" << (g_passed + g_failed) << " passed\n";
    return g_failed == 0 ? 0 : 1;
}

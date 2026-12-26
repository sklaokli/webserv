#include "common/TestHarness.hpp"
#include "config/Config.hpp"
#include "http/FileMethodHandler.hpp"
#include "http/HttpResponse.hpp"
#include "http/MultipartParser.hpp"
#include "http/Router.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using TestHarness::beginCase;
using TestHarness::checkBool;
using TestHarness::checkContains;
using TestHarness::checkInt;
using TestHarness::checkNotContains;
using TestHarness::checkStr;
using TestHarness::countOpenFds;
using TestHarness::endCase;
using TestHarness::makeDir;
using TestHarness::pathExists;
using TestHarness::readBytes;
using TestHarness::removeTree;
using TestHarness::writeBytes;

static std::string headerValue(const HttpResponse& res,
                               const std::string& key) {
	return res.getHeader(key);
}

struct Fixture {
	std::string base;
	std::string root;
	std::string uploads;
	std::string evalStore;
	std::string roStore;
	std::string aliasDir;
	std::string secret;
	std::string confPath;

	Fixture() {
		base = "/tmp/webserv_upload_test_" + Utils::toString(getpid());
		removeTree(base);
		root = base + "/www";
		uploads = root + "/uploads";
		evalStore = base + "/eval_store";
		roStore = base + "/ro_store";
		aliasDir = base + "/alias_files";
		secret = base + "/secret.txt";
		confPath = base + "/test.conf";

		makeDir(base);
		makeDir(root);
		makeDir(uploads);
		makeDir(uploads + "/sub");
		makeDir(root + "/files");
		makeDir(root + "/files/sub");
		makeDir(root + "/cgi-bin");
		makeDir(evalStore);
		makeDir(roStore);
		makeDir(aliasDir);

		writeBytes(secret, "OUTSIDE SECRET");
		if (symlink(secret.c_str(), (uploads + "/outside_link").c_str()) != 0)
			throw std::runtime_error("symlink failed");
		if (mkfifo((uploads + "/pipe").c_str(), 0600) != 0)
			throw std::runtime_error("mkfifo failed");
		writeBytes(root + "/files/delme.txt", "delete via root");
		writeBytes(aliasDir + "/adel.txt", "delete via alias");
		writeBytes(roStore + "/locked.txt", "cannot delete");
		chmod(roStore.c_str(), 0500);
		writeBytes(root + "/cgi-bin/run.py", "print('hi')");

		std::ostringstream conf;
		conf << "server {\n"
		     << "    listen 18998;\n"
		     << "    root " << root << ";\n"
		     << "    index index.html;\n"
		     << "    client_max_body_size 1M;\n"
		     << "    location / { allow_methods GET; }\n"
		     << "    location /uploads {\n"
		     << "        allow_methods GET POST DELETE;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << uploads << ";\n"
		     << "    }\n"
		     << "    location /eval-upload {\n"
		     << "        allow_methods GET POST DELETE;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << evalStore << ";\n"
		     << "    }\n"
		     << "    location /unlimited {\n"
		     << "        allow_methods POST DELETE;\n"
		     << "        client_max_body_size 0;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << uploads << ";\n"
		     << "    }\n"
		     << "    location /put_test {\n"
		     << "        allow_methods GET PUT DELETE;\n"
		     << "        alias " << aliasDir << ";\n"
		     << "    }\n"
		     << "    location /small {\n"
		     << "        allow_methods POST DELETE;\n"
		     << "        client_max_body_size 100;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << uploads << ";\n"
		     << "    }\n"
		     << "    location /disabled {\n"
		     << "        allow_methods POST DELETE;\n"
		     << "        upload_enable off;\n"
		     << "        upload_store " << uploads << ";\n"
		     << "    }\n"
		     << "    location /missing-store {\n"
		     << "        allow_methods POST;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << base << "/does-not-exist;\n"
		     << "    }\n"
		     << "    location /ro-store {\n"
		     << "        allow_methods POST DELETE;\n"
		     << "        upload_enable on;\n"
		     << "        upload_store " << roStore << ";\n"
		     << "    }\n"
		     << "    location /files { allow_methods GET DELETE; }\n"
		     << "    location /alias-del {\n"
		     << "        allow_methods GET DELETE;\n"
		     << "        alias " << aliasDir << ";\n"
		     << "    }\n"
		     << "    location /cgi-bin {\n"
		     << "        allow_methods GET POST;\n"
		     << "        client_max_body_size 50;\n"
		     << "        cgi_ext .py /usr/bin/python3;\n"
		     << "    }\n"
		     << "    location /get-only { allow_methods GET; }\n"
		     << "}\n";
		writeBytes(confPath, conf.str());
	}

	~Fixture() {
		removeTree(base);
	}
};

static void testUploadConfigAndLimits(const ServerConfig& server,
                                      const Fixture& fix) {
	beginCase("upload_config_and_limits");
	checkInt(Router::route("POST", "/disabled/a.bin",
	                       "application/octet-stream", "abc", server)
	             .response.status,
	         403, "upload_enable off -> 403");
	checkInt(Router::route("POST", "/missing-store/a.bin",
	                       "application/octet-stream", "abc", server)
	             .response.status,
	         404, "missing upload_store -> 404");
	checkInt(Router::route("POST", "/ro-store/a.bin",
	                       "application/octet-stream", "abc", server)
	             .response.status,
	         403, "read-only upload_store -> 403");

	ServerConfig manual;
	manual.setRoot(fix.root);
	LocationConfig emptyStore("/nostore");
	emptyStore.addAllowedMethod("POST");
	emptyStore.setUploadEnable(true);
	manual.addLocation(emptyStore);
	checkInt(Router::route("POST", "/nostore/a.bin", "application/octet-stream",
	                       "abc", manual)
	             .response.status,
	         403, "empty upload_store -> 403");

	RouteResult exact =
	    Router::route("POST", "/small/exact.bin", "application/octet-stream",
	                  std::string(100, 'A'), server);
	checkInt(exact.response.status, 201, "exact max_body_size -> 201");
	checkStr(headerValue(exact.response, "Location"), "/small/exact.bin",
	         "exact upload Location");
	checkStr(readBytes(fix.uploads + "/exact.bin"), std::string(100, 'A'),
	         "exact upload bytes on disk");

	RouteResult over =
	    Router::route("POST", "/small/over.bin", "application/octet-stream",
	                  std::string(101, 'A'), server);
	checkInt(over.response.status, 413, "over max_body_size -> 413");
	checkBool(pathExists(fix.uploads + "/over.bin"), false,
	          "rejected 413 not saved");

	RouteResult cgiOk = Router::route("POST", "/cgi-bin/run.py", "text/plain",
	                                  std::string(50, 'x'), server);
	checkInt(cgiOk.action, RouteResult::CGI_HANDLER,
	         "POST CGI within limit delegates");
	RouteResult cgiOver = Router::route("POST", "/cgi-bin/run.py", "text/plain",
	                                    std::string(51, 'x'), server);
	checkInt(cgiOver.response.status, 413, "POST CGI over limit -> 413");
	endCase();
}

static void testRawBinaryUpload(const ServerConfig& server,
                                const Fixture& fix) {
	beginCase("raw_binary_upload");
	std::string payload("\x00\x01\x02hello\r\n--boundary\xff\xfe", 23);
	payload.append(40000, '\0');
	payload += "TAIL";

	RouteResult created =
	    Router::route("POST", "/uploads/blob.bin", "application/octet-stream",
	                  payload, server);
	checkInt(created.response.status, 201, "raw upload 201");
	checkStr(headerValue(created.response, "Location"), "/uploads/blob.bin",
	         "raw upload Location");
	checkStr(readBytes(fix.uploads + "/blob.bin"), payload,
	         "raw binary uncorrupted on disk");

	RouteResult fetched = Router::route("GET", "/uploads/blob.bin", server);
	checkInt(fetched.response.status, 200, "GET uploaded file 200");
	checkStr(fetched.response.body, payload, "GET matches uploaded bytes");

	RouteResult clash = Router::route(
	    "POST", "/uploads/blob.bin", "application/octet-stream", "new", server);
	checkInt(clash.response.status, 409, "overwrite blocked 409");
	checkStr(readBytes(fix.uploads + "/blob.bin"), payload,
	         "existing file untouched on 409");

	checkInt(Router::route("POST", "/uploads/", "application/octet-stream", "x",
	                       server)
	             .response.status,
	         403, "missing filename 403");
	checkInt(Router::route("POST", "/uploads/sub/a.bin",
	                       "application/octet-stream", "x", server)
	             .response.status,
	         403, "nested path blocked 403");
	checkInt(Router::route("POST", "/uploads/a.json", "application/json", "{}",
	                       server)
	             .response.status,
	         415, "unsupported media type 415");
	checkInt(Router::route("POST", "/uploads/a.bin", "", "x", server)
	             .response.status,
	         400, "empty Content-Type 400");

	const std::string rootUpConf = fix.base + "/root_up.conf";
	writeBytes(rootUpConf, "server { listen 18997; root " + fix.uploads +
	                           "; location / { allow_methods GET POST DELETE; "
	                           "upload_enable on; upload_store " +
	                           fix.uploads + "; } }\n");
	const Config cfg = Config::load(rootUpConf);
	RouteResult rootUp =
	    Router::route("POST", "/rootfile.bin", "application/octet-stream",
	                  "rootdata", cfg.getServers()[0]);
	checkInt(rootUp.response.status, 201, "root location raw upload 201");
	checkStr(headerValue(rootUp.response, "Location"), "/rootfile.bin",
	         "root upload Location");
	endCase();
}

static void testMultipartParserAndUpload(const ServerConfig& server,
                                         const Fixture& fix) {
	beginCase("multipart_upload_rollback");
	const std::string b = "----WebKitFormBoundary7MA4YWxkTrZu0gW";
	std::string bin("\x89PNG\r\n\x1a\n\x00\x00\x00\r\n--notaboundary\x00", 28);
	std::string body = "--" + b + "\r\n" +
	                   "Content-Disposition: form-data; name=\"note\"\r\n\r\n" +
	                   "plain text\r\n" + "--" + b + "\r\n" +
	                   "Content-Disposition: form-data; name=\"empty\"; "
	                   "filename=\"\"\r\n\r\n" +
	                   "\r\n" + "--" + b + "\r\n" +
	                   "Content-Disposition: form-data; name=\"file\"; "
	                   "filename=\"my photo (1).png\"\r\n" +
	                   "Content-Type: image/png\r\n" +
	                   "Content-Transfer-Encoding: binary\r\n\r\n" + bin +
	                   "\r\n--" + b + "--\r\n";

	RouteResult up = Router::route("POST", "/uploads",
	                               "multipart/form-data; boundary=" + b + "; ",
	                               body, server);
	checkInt(up.response.status, 201, "multipart binary + trailing ; -> 201");
	checkStr(headerValue(up.response, "Location"),
	         "/uploads/my%20photo%20%281%29.png", "encoded Location header");
	checkStr(readBytes(fix.uploads + "/my photo (1).png"), bin,
	         "multipart binary bytes intact");

	std::string overlapPayload = "start\r\n--a--a--a";
	std::string overlapBody = "--a--a--a\r\n"
	                          "--a--a\r\n"
	                          "Content-Disposition: form-data; name=\"f1\"; "
	                          "filename=\"overlap.bin\"\r\n\r\n" +
	                          overlapPayload +
	                          "\r\n--a--a\r\n"
	                          "Content-Disposition: form-data; name=\"f2\"; "
	                          "filename=\"empty.txt\"\r\n\r\n"
	                          "\r\n--a--a--\r\n";
	RouteResult ov = Router::route("POST", "/uploads",
	                               "multipart/form-data; boundary=\"a--a\"",
	                               overlapBody, server);
	checkInt(ov.response.status, 201, "overlapping boundary multi-file -> 201");
	checkStr(headerValue(ov.response, "X-Content-Type-Options"), "nosniff",
	         "multi-file nosniff header");
	checkContains(ov.response.body,
	              "/uploads/overlap.bin\n/uploads/empty.txt\n",
	              "multi-file response lists URLs");
	checkStr(readBytes(fix.uploads + "/overlap.bin"), overlapPayload,
	         "overlapping boundary payload intact");
	checkBool(pathExists(fix.uploads + "/empty.txt") &&
	              readBytes(fix.uploads + "/empty.txt").empty(),
	          true, "0-byte multipart file created");

	writeBytes(fix.uploads + "/exists.txt", "old");
	std::string rollbackBody =
	    "--RB\r\n"
	    "Content-Disposition: form-data; name=\"a\"; filename=\"first.txt\"\r\n"
	    "\r\n1\r\n"
	    "--RB\r\n"
	    "Content-Disposition: form-data; name=\"b\"; "
	    "filename=\"exists.txt\"\r\n"
	    "\r\n2\r\n"
	    "--RB--\r\n";
	RouteResult rb =
	    Router::route("POST", "/uploads", "multipart/form-data; boundary=RB",
	                  rollbackBody, server);
	checkInt(rb.response.status, 409, "multi-file clash -> 409");
	checkBool(pathExists(fix.uploads + "/first.txt"), false,
	          "first file rolled back on 409");

	const char* badNames[] = {"../evil.txt", "../../etc/passwd",
	                          "sub/a.txt",   "a\\\\b.txt",
	                          "bad.",        "bad "};
	bool allBlocked = true;
	for (std::size_t i = 0; i < sizeof(badNames) / sizeof(badNames[0]); ++i) {
		std::string badBody =
		    std::string("--RB\r\nContent-Disposition: form-data; name=\"f\"; "
		                "filename=\"") +
		    badNames[i] + "\"\r\n\r\nx\r\n--RB--\r\n";
		if (Router::route("POST", "/uploads",
		                  "multipart/form-data; boundary=RB", badBody, server)
		        .response.status != 403) {
			allBlocked = false;
		}
	}
	checkBool(allBlocked, true, "traversal filenames rejected 403");

	std::string b64Body =
	    "--RB\r\n"
	    "Content-Disposition: form-data; name=\"f\"; filename=\"b64.txt\"\r\n"
	    "Content-Transfer-Encoding: base64\r\n\r\nYWJj\r\n--RB--\r\n";
	checkInt(Router::route("POST", "/uploads",
	                       "multipart/form-data; boundary=RB", b64Body, server)
	             .response.status,
	         415, "base64 CTE -> 415");

	std::string noFileBody =
	    "--RB\r\n"
	    "Content-Disposition: form-data; name=\"k\"\r\n\r\nv\r\n--RB--\r\n";
	checkInt(Router::route("POST", "/uploads",
	                       "multipart/form-data; boundary=RB", noFileBody,
	                       server)
	             .response.status,
	         400, "text-only multipart -> 400");
	endCase();
}

static void testDeleteHandler(const ServerConfig& server, const Fixture& fix) {
	beginCase("delete_handler_and_security");
	RouteResult del =
	    Router::route("DELETE", "/uploads/blob.bin", "", "", server);
	checkInt(del.response.status, 204, "DELETE existing file -> 204");
	std::string wire204 = del.response.serialize();
	checkNotContains(wire204, "Content-Length", "204 omits Content-Length");
	checkBool(pathExists(fix.uploads + "/blob.bin"), false, "file removed");
	checkInt(Router::route("GET", "/uploads/blob.bin", server).response.status,
	         404, "GET after DELETE -> 404");
	checkInt(Router::route("DELETE", "/uploads/blob.bin", "", "", server)
	             .response.status,
	         404, "DELETE missing -> 404");

	RouteResult evalUp =
	    Router::route("POST", "/eval-upload/item.bin",
	                  "application/octet-stream", "evaldata", server);
	checkInt(evalUp.response.status, 201, "eval-upload POST -> 201");
	RouteResult evalGet =
	    Router::route("GET", headerValue(evalUp.response, "Location"), server);
	checkInt(evalGet.response.status, 200,
	         "GET via upload_store Location -> 200");
	checkStr(evalGet.response.body, "evaldata", "GET upload_store body");
	RouteResult evalDel = Router::route(
	    "DELETE", headerValue(evalUp.response, "Location"), "", "", server);
	checkInt(evalDel.response.status, 204,
	         "DELETE via upload_store Location -> 204");
	checkBool(pathExists(fix.evalStore + "/item.bin"), false,
	          "eval_store file removed");

	// client_max_body_size 0 on location overrides server 1M limit
	const std::string bigBody(1048576 + 16, 'A');
	RouteResult unlim =
	    Router::route("POST", "/unlimited/big.bin", "application/octet-stream",
	                  bigBody, server);
	checkInt(unlim.response.status, 201, "location max_body 0 overrides 1M");
	checkInt(Router::route("DELETE", "/unlimited/big.bin", "", "", server)
	             .response.status,
	         204, "cleanup unlimited upload");

	// Dotfile upload blocked
	checkInt(Router::route("POST", "/uploads/.env", "application/octet-stream",
	                       "SECRET=1", server)
	             .response.status,
	         403, "dotfile raw upload blocked 403");

	// PUT create, overwrite, and security checks
	RouteResult putNew = Router::route("PUT", "/put_test/created.txt",
	                                   "text/plain", "first", server);
	checkInt(putNew.response.status, 201, "PUT new file -> 201");
	checkStr(readBytes(fix.aliasDir + "/created.txt"), "first",
	         "PUT new file bytes");
	RouteResult putOver = Router::route("PUT", "/put_test/created.txt",
	                                    "text/plain", "second", server);
	checkInt(putOver.response.status, 200, "PUT overwrite -> 200");
	checkStr(readBytes(fix.aliasDir + "/created.txt"), "second",
	         "PUT overwrite bytes");
	checkInt(
	    Router::route("PUT", "/put_test/.hidden", "text/plain", "x", server)
	        .response.status,
	    403, "PUT dotfile blocked 403");
	checkInt(Router::route("PUT", "/put_test/", "text/plain", "x", server)
	             .response.status,
	         403, "PUT trailing slash blocked 403");

	checkInt(Router::route("DELETE", "/files/delme.txt", "", "", server)
	             .response.status,
	         204, "DELETE via root -> 204");
	checkInt(Router::route("DELETE", "/alias-del/adel.txt", "", "", server)
	             .response.status,
	         204, "DELETE via alias -> 204");

	const char* dirUrls[] = {"/uploads",      "/uploads/",    "/uploads/sub",
	                         "/uploads/sub/", "/eval-upload", "/eval-upload/",
	                         "/files/sub"};
	bool allDirs403 = true;
	for (std::size_t i = 0; i < sizeof(dirUrls) / sizeof(dirUrls[0]); ++i) {
		if (Router::route("DELETE", dirUrls[i], "", "", server)
		        .response.status != 403) {
			allDirs403 = false;
		}
	}
	checkBool(allDirs403, true, "directory deletion blocked 403");

	writeBytes(fix.uploads + "/keep.txt", "keep");
	checkInt(Router::route("DELETE", "/uploads/keep.txt/", "", "", server)
	             .response.status,
	         404, "file with trailing slash -> 404");
	checkBool(pathExists(fix.uploads + "/keep.txt"), true,
	          "trailing slash target untouched");

	checkInt(Router::route("DELETE", "/uploads/outside_link", "", "", server)
	             .response.status,
	         403, "symlink DELETE blocked 403");
	checkBool(pathExists(fix.secret), true,
	          "external symlink target untouched");
	checkInt(Router::route("DELETE", "/uploads/pipe", "", "", server)
	             .response.status,
	         403, "FIFO DELETE blocked 403");
	checkInt(Router::route("DELETE", "/ro-store/locked.txt", "", "", server)
	             .response.status,
	         403, "read-only dir DELETE 403");
	checkInt(Router::route("DELETE", "/uploads/../secret.txt", "", "", server)
	             .response.status,
	         403, "traversal DELETE 403");
	checkBool(pathExists(fix.secret), true, "traversal target untouched");

	RouteResult disallowed =
	    Router::route("DELETE", "/get-only/x", "", "", server);
	checkInt(disallowed.response.status, 405, "disallowed DELETE -> 405");
	checkStr(headerValue(disallowed.response, "Allow"), "GET",
	         "405 Allow header");
	endCase();
}

static void testNoFdLeaks(const ServerConfig& server) {
	beginCase("no_fd_leaks");
	const int before = countOpenFds();
	for (int i = 0; i < 60; ++i) {
		std::string url = "/uploads/cycle_" + Utils::toString(i) + ".bin";
		(void)Router::route("POST", url, "application/octet-stream",
		                    "0123456789", server);
		(void)Router::route("DELETE", url, "", "", server);
	}
	for (int i = 0; i < 100; ++i)
		(void)Router::route("DELETE", "/uploads/missing", "", "", server);
	const int after = countOpenFds();
	checkInt(after, before, "open fd count unchanged after 220 file ops");
	endCase();
}

int main(int argc, char** argv) {
	if (!TestHarness::parseArgs(argc, argv)) return 2;

	Logger::setLogLevel(Logger::ERROR);
	TestHarness::beginSuite("webserv upload", 28, 26);
	try {
		Fixture fix;
		const Config config = Config::load(fix.confPath);
		const ServerConfig& server = config.getServers()[0];

		testUploadConfigAndLimits(server, fix);
		testRawBinaryUpload(server, fix);
		testMultipartParserAndUpload(server, fix);
		testDeleteHandler(server, fix);
		testNoFdLeaks(server);
	} catch (const std::exception& e) {
		std::cerr << "Test harness error: " << e.what() << "\n";
		return 1;
	}
	return TestHarness::finishSuite();
}

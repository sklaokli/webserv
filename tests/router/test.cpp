#include "config/Config.hpp"
#include "http/AutoIndex.hpp"
#include "http/HttpResponse.hpp"
#include "http/MimeTypes.hpp"
#include "http/PathResolver.hpp"
#include "http/Router.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

static int gPassed = 0;
static int gFailed = 0;
static bool gDetails = false;
static std::size_t gNameWidth = 26;
static std::string gOkMarker = "[OK]";
static std::string gKoMarker = "[KO]";

static void initColors() {
	if (!isatty(STDOUT_FILENO)) return;
	const char* noColor = std::getenv("NO_COLOR");
	if (noColor != NULL && noColor[0] != '\0') return;
	const char* term = std::getenv("TERM");
	if (term != NULL && std::string(term) == "dumb") return;
	gOkMarker = "\033[32m[OK]\033[0m";
	gKoMarker = "\033[31m[KO]\033[0m";
}

static void beginCase(const std::string& name) {
	if (gDetails) {
		std::cout << name << "\n  Checks\n";
	} else {
		std::cout << std::left << std::setw(static_cast<int>(gNameWidth))
		          << name;
	}
}

static void endCase() {
	std::cout << "\n";
	if (gDetails) std::cout << "\n";
}

static void report(bool ok, const std::string& label,
                   const std::string& expected, const std::string& actual) {
	if (ok) {
		++gPassed;
	} else {
		++gFailed;
	}
	const std::string& marker = ok ? gOkMarker : gKoMarker;
	if (!gDetails) {
		std::cout << "  " << marker;
		return;
	}
	std::size_t width = 24;
	if (label.size() > width) width = label.size();
	std::cout << "    " << marker << " " << std::left
	          << std::setw(static_cast<int>(width)) << label
	          << "  expected: " << expected << "\n"
	          << std::string(width + 11, ' ') << "actual:   " << actual << "\n";
}

static void checkBool(bool actual, bool expected, const std::string& label) {
	report(actual == expected, label, expected ? "true" : "false",
	       actual ? "true" : "false");
}

static void checkInt(int actual, int expected, const std::string& label) {
	report(actual == expected, label, Utils::toString(expected),
	       Utils::toString(actual));
}

static void checkStr(const std::string& actual, const std::string& expected,
                     const std::string& label) {
	report(actual == expected, label, expected, actual);
}

static void checkContains(const std::string& haystack,
                          const std::string& needle, const std::string& label) {
	report(haystack.find(needle) != std::string::npos, label,
	       "contains '" + needle + "'",
	       haystack.size() > 80 ? haystack.substr(0, 80) + "..." : haystack);
}

static void checkNotContains(const std::string& haystack,
                             const std::string& needle,
                             const std::string& label) {
	report(haystack.find(needle) == std::string::npos, label,
	       "omits '" + needle + "'",
	       haystack.size() > 80 ? haystack.substr(0, 80) + "..." : haystack);
}

static void makeDir(const std::string& path) {
	if (mkdir(path.c_str(), 0755) != 0)
		throw std::runtime_error("mkdir failed: " + path);
}

static void writeBytes(const std::string& path, const std::string& data) {
	std::ofstream out(path.c_str(), std::ios::out | std::ios::binary);
	if (!out) throw std::runtime_error("writeBytes failed: " + path);
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	out.close();
	if (out.fail())
		throw std::runtime_error("writeBytes close failed: " + path);
}

static void removeTree(const std::string& path) {
	struct stat info;
	if (lstat(path.c_str(), &info) != 0) return;
	if (S_ISDIR(info.st_mode)) {
		chmod(path.c_str(), 0700);
		DIR* dir = opendir(path.c_str());
		if (dir != NULL) {
			struct dirent* entry;
			while ((entry = readdir(dir)) != NULL) {
				std::string name = entry->d_name;
				if (name == "." || name == "..") continue;
				removeTree(path + "/" + name);
			}
			closedir(dir);
		}
		rmdir(path.c_str());
	} else {
		chmod(path.c_str(), 0600);
		std::remove(path.c_str());
	}
}

static int countOpenFds() {
	DIR* dir = opendir("/proc/self/fd");
	if (dir == NULL) return -1;
	int count = 0;
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		std::string name = entry->d_name;
		if (name != "." && name != "..") ++count;
	}
	closedir(dir);
	return count;
}

static std::string headerValue(const HttpResponse& res,
                               const std::string& key) {
	std::map<std::string, std::string>::const_iterator it =
	    res.headers.find(key);
	return it == res.headers.end() ? "" : it->second;
}

struct Fixture {
	std::string base;
	std::string root;
	std::string alias;
	std::string secret;
	std::string confPath;
	std::string binarySample;

	Fixture() {
		base = "/tmp/webserv_router_test_" + Utils::toString(getpid());
		removeTree(base);
		root = base + "/site";
		alias = base + "/alias";
		secret = base + "/secret.txt";
		confPath = base + "/test.conf";

		makeDir(base);
		makeDir(root);
		makeDir(alias);
		const char* dirs[] = {"assets",
		                      "listing",
		                      "listing/sub",
		                      "off",
		                      "indexed",
		                      "restricted",
		                      "private",
		                      "cgidir",
		                      "bad-index",
		                      "dir-index",
		                      "dir-index/index.html",
		                      "alias2"};
		for (std::size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i)
			makeDir(root + "/" + dirs[i]);

		writeBytes(root + "/index.html", "<h1>home</h1>");
		writeBytes(root + "/.html", "dotfile");
		writeBytes(root + "/.hidden.html", "hidden html");
		writeBytes(root + "/.py", "dotfile py");
		writeBytes(root + "/alias2/page.txt", "not aliased");
		writeBytes(root + "/assets/theme.css", "body { color: red; }");
		writeBytes(root + "/assets/app.js", "let hello = true;");
		binarySample.assign("\x89PNG\r\n\x1a\n\x00\x01\xff\xfe", 12);
		writeBytes(root + "/assets/image.PNG", binarySample);
		writeBytes(root + "/assets/unknown.blob",
		           std::string("\x00\xff\x01", 3));
		writeBytes(root + "/custom404.html", "<h1>custom missing</h1>");
		writeBytes(root + "/custom405.html", "<h1>custom method</h1>");
		writeBytes(root + "/indexed/home.html", "configured index");
		writeBytes(root + "/indexed/index.html", "wrong index");
		writeBytes(root + "/cgidir/index.py", "CGI SOURCE SECRET");
		writeBytes(root + "/script.py", "CGI SOURCE SECRET");
		writeBytes(alias + "/file.txt", "alias content");
		writeBytes(alias + "/index.html", "alias index");
		writeBytes(alias + "/youpi.bla", "CGI BLA");
		writeBytes(root + "/listing/a <&\"?#%.txt", "special file");
		writeBytes(root + "/listing/large.txt", std::string(2048, 'x'));
		writeBytes(root + "/listing/sub/index.html", "subdirectory index");
		writeBytes(secret, "OUTSIDE SECRET");

		if (symlink(secret.c_str(), (root + "/leak").c_str()) != 0 ||
		    symlink(base.c_str(), (root + "/escape").c_str()) != 0 ||
		    symlink(secret.c_str(), (root + "/listing/link").c_str()) != 0 ||
		    symlink((root + "/index.html").c_str(),
		            (root + "/internal-link").c_str()) != 0 ||
		    symlink((base + "/not-there").c_str(),
		            (root + "/broken").c_str()) != 0 ||
		    symlink(secret.c_str(), (root + "/bad-index/index.html").c_str()) !=
		        0) {
			throw std::runtime_error("symlink failed");
		}
		if (mkfifo((root + "/pipe").c_str(), 0600) != 0)
			throw std::runtime_error("mkfifo failed");
		writeBytes(root + "/denied.txt", "hidden");
		chmod((root + "/denied.txt").c_str(), 0);
		writeBytes(root + "/private/secret.txt", "private");
		chmod((root + "/private").c_str(), 0600);

		std::ostringstream conf;
		conf << "server {\n"
		     << "    listen 18999;\n"
		     << "    root " << root << ";\n"
		     << "    index index.html;\n"
		     << "    error_page 404 /custom404.html;\n"
		     << "    error_page 405 custom405.html;\n"
		     << "    location / {\n"
		     << "        allow_methods GET HEAD POST;\n"
		     << "        autoindex off;\n"
		     << "        cgi_ext .py /usr/bin/python3;\n"
		     << "    }\n"
		     << "    location /listing/ {\n"
		     << "        allow_methods GET HEAD;\n"
		     << "        autoindex on;\n"
		     << "    }\n"
		     << "    location /off/ { autoindex off; }\n"
		     << "    location /indexed/ { index home.html; }\n"
		     << "    location /restricted/ { allow_methods POST DELETE; }\n"
		     << "    location /move { return 301 /new-path; }\n"
		     << "    location /assets/ {\n"
		     << "        root " << root << ";\n"
		     << "        allow_methods GET HEAD;\n"
		     << "    }\n"
		     << "    location /alias/ {\n"
		     << "        alias " << alias << ";\n"
		     << "        allow_methods GET HEAD POST;\n"
		     << "        cgi_ext .bla /bin/true;\n"
		     << "    }\n"
		     << "    location /alias/deep/ { return 302 /deep-wins; }\n"
		     << "    location /cgidir/ {\n"
		     << "        index index.py;\n"
		     << "        allow_methods GET POST;\n"
		     << "        cgi_ext .py /usr/bin/python3;\n"
		     << "    }\n"
		     << "    location /bad-index/ { autoindex on; }\n"
		     << "    location /dir-index/ { autoindex on; }\n"
		     << "}\n";
		writeBytes(confPath, conf.str());
	}

	~Fixture() {
		removeTree(base);
	}
};

static void testRoutingAndPrefix(const ServerConfig& server,
                                 const Fixture& fix) {
	beginCase("routing_prefix_alias");
	RouteResult home = Router::route("GET", "/", server);
	checkInt(home.response.status, 200, "GET / status");
	checkStr(home.response.body, "<h1>home</h1>", "GET / body");
	checkStr(headerValue(home.response, "Content-Type"), "text/html",
	         "GET / mime");

	RouteResult deep = Router::route("GET", "/alias/deep/x", server);
	checkInt(deep.response.status, 302, "deep prefix wins status");
	checkStr(headerValue(deep.response, "Location"), "/deep-wins",
	         "deep prefix location");

	RouteResult sibling = Router::route("GET", "/alias2/page.txt", server);
	checkInt(sibling.response.status, 200, "/alias2 skips /alias");
	checkStr(sibling.response.body, "not aliased", "/alias2 body");

	RouteResult aliasFile = Router::route("GET", "/alias/file.txt", server);
	checkInt(aliasFile.response.status, 200, "alias file status");
	checkStr(aliasFile.response.body, "alias content", "alias file body");

	RouteResult aliasSlash = Router::route("GET", "/alias", server);
	checkInt(aliasSlash.response.status, 301, "alias dir redirect");
	checkStr(headerValue(aliasSlash.response, "Location"), "/alias/",
	         "alias dir location");

	RouteResult redir = Router::route("GET", "/move/anything", server);
	checkInt(redir.response.status, 301, "return redirect status");
	checkStr(headerValue(redir.response, "Location"), "/new-path",
	         "return redirect location");

	const std::string rootAliasConf = fix.base + "/alias_root.conf";
	writeBytes(rootAliasConf, "server { listen 18001; location / { alias " +
	                              fix.alias + "; allow_methods GET; } }\n");
	const Config cfg = Config::load(rootAliasConf);
	RouteResult ra = Router::route("GET", "/file.txt", cfg.getServers()[0]);
	checkStr(ra.response.body, "alias content", "alias at /");
	endCase();
}

static void testMethodsAndCgi(const ServerConfig& server) {
	beginCase("methods_allow_cgi");
	RouteResult disallowed = Router::route("GET", "/restricted/file", server);
	checkInt(disallowed.response.status, 405, "405 status");
	checkStr(headerValue(disallowed.response, "Allow"), "POST, DELETE",
	         "Allow header");
	checkContains(disallowed.response.body, "custom method", "custom 405 body");

	RouteResult emptyMethod = Router::route("", "/", server);
	checkInt(emptyMethod.response.status, 400, "empty method 400");

	RouteResult postDeleg = Router::route("POST", "/restricted/new", server);
	checkInt(postDeleg.action, RouteResult::METHOD_HANDLER,
	         "POST delegates to method handler");

	RouteResult cgiGet = Router::route("GET", "/script.py", server);
	checkInt(cgiGet.action, RouteResult::CGI_HANDLER, "GET .py -> CGI");
	checkNotContains(cgiGet.response.body, "CGI SOURCE SECRET",
	                 "GET .py hides source");

	RouteResult cgiPost = Router::route("POST", "/script.py", server);
	checkInt(cgiPost.action, RouteResult::CGI_HANDLER, "POST .py -> CGI");

	RouteResult cgiAlias = Router::route("POST", "/alias/youpi.bla", server);
	checkInt(cgiAlias.action, RouteResult::CGI_HANDLER,
	         "POST alias .bla -> CGI");
	checkStr(cgiAlias.relativePath, "/youpi.bla", "alias CGI relativePath");

	RouteResult cgiIdx = Router::route("GET", "/cgidir/", server);
	checkInt(cgiIdx.action, RouteResult::CGI_HANDLER, "CGI index -> CGI");
	checkStr(cgiIdx.relativePath, "/cgidir/index.py", "CGI index single slash");

	RouteResult dotPy = Router::route("GET", "/.py", server);
	checkInt(dotPy.action, RouteResult::RESPONSE, "dotfile /.py not CGI");
	checkStr(headerValue(dotPy.response, "Content-Type"),
	         "application/octet-stream", "dotfile /.py mime");
	endCase();
}

static void testSecurityAndTraversal(const ServerConfig& server) {
	beginCase("security_traversal_perms");
	const char* traversals[] = {"/../../../../etc/passwd",
	                            "/a/../index.html",
	                            "/%2e%2e/secret.txt",
	                            "/%2E%2E%2Fsecret.txt",
	                            "/alias/%2e%2e/secret.txt",
	                            "/listing/.%2e/secret.txt",
	                            "/../move",
	                            "/a/b/.."};
	bool allBlocked = true;
	for (std::size_t i = 0; i < sizeof(traversals) / sizeof(traversals[0]);
	     ++i) {
		RouteResult r = Router::route("GET", traversals[i], server);
		if ((r.response.status != 403 && r.response.status != 404) ||
		    r.response.body.find("OUTSIDE SECRET") != std::string::npos) {
			allBlocked = false;
		}
	}
	checkBool(allBlocked, true, "all traversal attempts blocked");

	const char* malformed[] = {"/bad%",
	                           "/bad%zz",
	                           "/%00",
	                           "/%0d%0aInjected:yes",
	                           "/back\\slash",
	                           "/%5c",
	                           "relative",
	                           "/a#fragment",
	                           "/?a=\r\nInjected:yes"};
	bool all400 = true;
	for (std::size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i) {
		if (Router::route("GET", malformed[i], server).response.status != 400)
			all400 = false;
	}
	checkBool(all400, true, "malformed targets 400");

	checkInt(Router::route("GET", "/%2569ndex.html", server).response.status,
	         404, "no double decode");
	checkInt(Router::route("GET", "/%69ndex.html", server).response.status, 200,
	         "single decode");

	const char* blockedFs[] = {"/leak",   "/escape/secret.txt",
	                           "/broken", "/internal-link",
	                           "/pipe",   "/bad-index/"};
	bool fsSafe = true;
	for (std::size_t i = 0; i < sizeof(blockedFs) / sizeof(blockedFs[0]); ++i) {
		RouteResult r = Router::route("GET", blockedFs[i], server);
		if ((r.response.status != 403 && r.response.status != 404) ||
		    r.response.body.find("OUTSIDE SECRET") != std::string::npos) {
			fsSafe = false;
		}
	}
	checkBool(fsSafe, true, "symlinks and FIFO blocked");

	checkInt(Router::route("GET", "/denied.txt", server).response.status, 403,
	         "mode 0000 file 403");
	checkInt(
	    Router::route("GET", "/private/secret.txt", server).response.status,
	    403, "mode 0600 dir 403");
	endCase();
}

static void testStaticMimeHeadAndErrors(const ServerConfig& server,
                                        const Fixture& fix) {
	beginCase("static_mime_head_errors");
	RouteResult css = Router::route("GET", "/assets/theme.css", server);
	checkStr(headerValue(css.response, "Content-Type"), "text/css", "css mime");
	checkStr(css.response.body, "body { color: red; }", "css body");

	RouteResult png = Router::route("GET", "/assets/image.PNG", server);
	checkStr(headerValue(png.response, "Content-Type"), "image/png",
	         "case-insensitive PNG mime");
	checkStr(png.response.body, fix.binarySample, "binary body intact");

	RouteResult dotHtml = Router::route("GET", "/.html", server);
	checkStr(headerValue(dotHtml.response, "Content-Type"),
	         "application/octet-stream", "dotfile /.html mime");

	RouteResult hiddenHtml = Router::route("GET", "/.hidden.html", server);
	checkStr(headerValue(hiddenHtml.response, "Content-Type"), "text/html",
	         "/.hidden.html mime");

	std::string getWire = png.response.serialize(false);
	std::string headWire = png.response.serialize(true);
	std::size_t sep = headWire.find("\r\n\r\n");
	checkBool(sep != std::string::npos && sep + 4 == headWire.size(), true,
	          "HEAD omits body");
	checkContains(headWire,
	              "Content-Length: " + Utils::toString(fix.binarySample.size()),
	              "HEAD keeps GET Content-Length");
	checkBool(getWire.size() == headWire.size() + fix.binarySample.size(), true,
	          "GET wire adds exact body");

	RouteResult idx = Router::route("GET", "/indexed/", server);
	checkStr(idx.response.body, "configured index", "configured index file");
	checkInt(Router::route("GET", "/dir-index/", server).response.status, 403,
	         "directory named index.html 403");
	checkInt(Router::route("GET", "/off/", server).response.status, 403,
	         "autoindex off 403");
	checkInt(Router::route("GET", "/index.html/", server).response.status, 404,
	         "file with trailing slash 404");

	RouteResult slashRedir = Router::route("GET", "/listing?q=a%20b", server);
	checkInt(slashRedir.response.status, 301, "dir missing slash 301");
	checkStr(headerValue(slashRedir.response, "Location"), "/listing/?q=a%20b",
	         "dir redirect preserves query");

	RouteResult missing = Router::route("GET", "/missing", server);
	checkInt(missing.response.status, 404, "missing 404");
	checkContains(missing.response.body, "custom missing", "custom 404 loaded");

	std::remove((fix.root + "/custom404.html").c_str());
	RouteResult fallback = Router::route("GET", "/missing", server);
	checkInt(fallback.response.status, 404, "fallback 404 status");
	checkContains(fallback.response.body, "404 Not Found", "default 404 page");

	if (symlink(fix.secret.c_str(), (fix.root + "/custom404.html").c_str()) ==
	    0) {
		RouteResult escaped = Router::route("GET", "/missing", server);
		checkNotContains(escaped.response.body, "OUTSIDE SECRET",
		                 "symlink custom error blocked");
	}
	endCase();
}

static void testAutoIndexAndResponse(const ServerConfig& server) {
	beginCase("autoindex_and_response");
	RouteResult listing = Router::route("GET", "/listing/", server);
	checkInt(listing.response.status, 200, "autoindex 200");
	checkStr(headerValue(listing.response, "Content-Type"),
	         "text/html; charset=utf-8", "autoindex content-type");
	checkContains(listing.response.body, "<!DOCTYPE html>", "valid doctype");
	checkContains(listing.response.body, "href=\"/\"", "parent link");
	checkContains(listing.response.body, "2.0 KiB", "human readable size");
	checkContains(listing.response.body, " UTC", "UTC modified date");
	checkContains(listing.response.body, "&lt;&amp;&quot;", "HTML escaped");
	checkNotContains(listing.response.body, "/listing/link", "symlink omitted");

	const std::string encodedSpecial = "/listing/a%20%3C%26%22%3F%23%25.txt";
	checkContains(listing.response.body, "href=\"" + encodedSpecial + "\"",
	              "href percent-encoded");
	RouteResult follow = Router::route("GET", encodedSpecial, server);
	checkInt(follow.response.status, 200, "encoded link clickable");
	checkStr(follow.response.body, "special file", "encoded link body");

	HttpResponse r204(204);
	r204.body = "ignored";
	std::string wire204 = r204.serialize();
	checkNotContains(wire204, "Content-Length", "204 omits Content-Length");
	checkNotContains(wire204, "ignored", "204 omits body");

	HttpResponse dupCl(200);
	dupCl.headers["content-length"] = "999";
	dupCl.body = "hi";
	std::string wireCl = dupCl.serialize();
	checkNotContains(wireCl, "content-length", "dedups lowercase CL");
	checkContains(wireCl, "Content-Length: 2\r\n", "emits exact CL");

	bool threw = false;
	try {
		HttpResponse bad(200);
		bad.headers["X-Test"] = "a\r\nEvil: 1";
		(void)bad.serialize();
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "header injection throws");
	endCase();
}

static void testNoFdLeaks(const ServerConfig& server) {
	beginCase("no_fd_leaks");
	const int before = countOpenFds();
	for (int i = 0; i < 150; ++i) {
		(void)Router::route("GET", "/index.html", server);
		(void)Router::route("GET", "/listing/", server);
		(void)Router::route("GET", "/missing", server);
		(void)Router::route("GET", "/leak", server);
	}
	const int after = countOpenFds();
	checkInt(after, before, "open fd count unchanged after 600 routes");
	endCase();
}

int main(int argc, char** argv) {
	if (argc == 2) {
		const std::string arg = argv[1];
		if (arg == "--details" || arg == "--verbose") {
			gDetails = true;
		} else if (arg != "--compact" && arg != "--named") {
			std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
			return 2;
		}
	} else if (argc > 2) {
		std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
		return 2;
	}

	Logger::setLogLevel(Logger::ERROR);
	initColors();

	std::cout << "[webserv router]\n\n";
	try {
		Fixture fix;
		const Config config = Config::load(fix.confPath);
		const ServerConfig& server = config.getServers()[0];

		testRoutingAndPrefix(server, fix);
		testMethodsAndCgi(server);
		testSecurityAndTraversal(server);
		testStaticMimeHeadAndErrors(server, fix);
		testAutoIndexAndResponse(server);
		testNoFdLeaks(server);
	} catch (const std::exception& e) {
		std::cerr << "Test harness error: " << e.what() << "\n";
		return 1;
	}

	if (!gDetails) std::cout << "\n";
	std::cout << gPassed << " OK, " << gFailed << " KO\n";
	return gFailed == 0 ? 0 : 1;
}

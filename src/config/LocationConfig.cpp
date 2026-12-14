#include "config/LocationConfig.hpp"
#include "utils/Utils.hpp"
#include <algorithm>

const int LocationConfig::StatusCodes::MIN;
const int LocationConfig::StatusCodes::MAX;
const int LocationConfig::StatusCodes::DEFAULT;

LocationConfig::LocationConfig()
    : _path("")
    , _allowedMethods()
    , _root("")
    , _alias("")
    , _index("")
    , _autoindex(false)
    , _redirectCode(0)
    , _redirectUrl("")
    , _uploadEnable(false)
    , _uploadStore("")
    , _cgiExt()
    , _clientMaxBodySize(0) {}

LocationConfig::LocationConfig(const std::string& path)
    : _path(Utils::normalizePath(path))
    , _allowedMethods()
    , _root("")
    , _alias("")
    , _index("")
    , _autoindex(false)
    , _redirectCode(0)
    , _redirectUrl("")
    , _uploadEnable(false)
    , _uploadStore("")
    , _cgiExt()
    , _clientMaxBodySize(0) {}

const std::string& LocationConfig::getPath() const {
	return _path;
}

const std::vector<std::string>& LocationConfig::getAllowedMethods() const {
	return _allowedMethods;
}

const std::string& LocationConfig::getRoot() const {
	return _root;
}

const std::string& LocationConfig::getAlias() const {
	return _alias;
}

const std::string& LocationConfig::getIndex() const {
	return _index;
}

bool LocationConfig::getAutoindex() const {
	return _autoindex;
}

int LocationConfig::getRedirectCode() const {
	return _redirectCode;
}

const std::string& LocationConfig::getRedirectUrl() const {
	return _redirectUrl;
}

bool LocationConfig::getUploadEnable() const {
	return _uploadEnable;
}

const std::string& LocationConfig::getUploadStore() const {
	return _uploadStore;
}

const LocationConfig::CgiMap& LocationConfig::getCgiExt() const {
	return _cgiExt;
}

size_t LocationConfig::getClientMaxBodySize() const {
	return _clientMaxBodySize;
}

void LocationConfig::addAllowedMethod(const std::string& method) {
	if (std::find(_allowedMethods.begin(), _allowedMethods.end(), method) ==
	    _allowedMethods.end()) {
		_allowedMethods.push_back(method);
	}
}

void LocationConfig::setRoot(const std::string& root) {
	_root = root;
}

void LocationConfig::setAlias(const std::string& alias) {
	_alias = alias;
}

void LocationConfig::setIndex(const std::string& index) {
	_index = index;
}

void LocationConfig::setAutoindex(bool autoindex) {
	_autoindex = autoindex;
}

void LocationConfig::setRedirect(int code, const std::string& url) {
	_redirectCode = code;
	_redirectUrl = url;
}

void LocationConfig::setUploadEnable(bool uploadEnable) {
	_uploadEnable = uploadEnable;
}

void LocationConfig::setUploadStore(const std::string& store) {
	_uploadStore = store;
}

void LocationConfig::addCgiExt(
    const std::string& ext, const std::string& handler) {
	_cgiExt[ext] = handler;
}

void LocationConfig::setClientMaxBodySize(size_t size) {
	_clientMaxBodySize = size;
}

bool LocationConfig::isMethodAllowed(const std::string& method) const {
	if (_allowedMethods.empty()) {
		return method == "GET";
	}
	return std::find(_allowedMethods.begin(), _allowedMethods.end(), method) !=
	       _allowedMethods.end();
}

bool LocationConfig::hasRedirect() const {
	return _redirectCode != 0 && !_redirectUrl.empty();
}

bool LocationConfig::hasCgi(const std::string& ext) const {
	return !getCgiHandler(ext).empty();
}

std::string LocationConfig::getCgiHandler(const std::string& ext) const {
	CgiMap::const_iterator it = _cgiExt.find(ext);
	if (it != _cgiExt.end()) {
		return it->second;
	}
	return "";
}

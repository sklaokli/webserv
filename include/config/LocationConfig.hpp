#ifndef LOCATIONCONFIG_HPP
#define LOCATIONCONFIG_HPP

#include <cstddef>
#include <map>
#include <string>
#include <vector>

class LocationConfig {
public:
	typedef std::map<std::string, std::string> CgiMap;
	enum { DEFAULT_REDIRECT_CODE = 302 };

	explicit LocationConfig(const std::string&);

	const std::string& getPath() const;
	const std::vector<std::string>& getAllowedMethods() const;
	const std::string& getRoot() const;
	const std::string& getAlias() const;
	const std::string& getIndex() const;
	bool getAutoindex() const;
	int getRedirectCode() const;
	const std::string& getRedirectUrl() const;
	bool getUploadEnable() const;
	const std::string& getUploadStore() const;
	const CgiMap& getCgiExt() const;
	std::size_t getClientMaxBodySize() const;

	void addAllowedMethod(const std::string&);
	void setRoot(const std::string&);
	void setAlias(const std::string&);
	void setIndex(const std::string&);
	void setAutoindex(bool);
	void setRedirect(int, const std::string&);
	void setUploadEnable(bool);
	void setUploadStore(const std::string&);
	void addCgiExt(const std::string&, const std::string&);
	void setClientMaxBodySize(std::size_t);

	bool isMethodAllowed(const std::string&) const;
	bool hasRedirect() const;
	bool hasCgi(const std::string&) const;
	bool hasClientMaxBodySize() const;
	std::string getCgiHandler(const std::string&) const;

	static bool isValidRedirectCode(int);

private:
	enum { MIN_REDIRECT_CODE = 300, MAX_REDIRECT_CODE = 399 };

	std::string _path;
	std::vector<std::string> _allowedMethods;
	std::string _root;
	std::string _alias;
	std::string _index;
	bool _autoindex;
	int _redirectCode;
	std::string _redirectUrl;
	bool _uploadEnable;
	std::string _uploadStore;
	CgiMap _cgiExt;
	std::size_t _clientMaxBodySize;
	bool _hasClientMaxBodySize;
};

#endif

#pragma once
// The certificate that lets a device know it is talking to BB.
//
// BB is its own certificate authority. bb.crt, which every device gets a copy of, is made once and stays. The
// certificate that the server shows is signed with it and is made anew at every start and when BB's addresses change, so
// a new address from the router needs no new copy.
#include <string>
#include <vector>

namespace bb {
	struct ServerCertificate {
		std::string certificate, key; // PEM
	};

	// The IPv4 addresses of this computer, sorted.
	std::vector<std::string> LocalAddresses();

	class CertificateAuthority {
	  public:
		// Reads bb.crt and ca.key in the folder, or makes them. Throws std::runtime_error.
		explicit CertificateAuthority(const std::string &folder);

		// For this computer's name, that name with .local, "localhost" and the addresses.
		ServerCertificate Issue(const std::vector<std::string> &addresses) const;

	  private:
		std::string certificate_, key_; // PEM
	};
} // namespace bb

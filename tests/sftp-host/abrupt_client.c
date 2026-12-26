/* Logs in, starts SFTP and closes the channel at once, so that EOF and CLOSE
 * reach the server together. usage: abrupt_client <port> <password> */
#include <stdlib.h>
#include <libssh/libssh.h>
#include <libssh/sftp.h>

int main(int argc, char **argv)
{
	ssh_session s = ssh_new();
	int port, off = 0;
	sftp_session sftp;

	if (argc != 3 || !s)
		return 2;
	port = atoi(argv[1]);
	ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &off);
	ssh_options_set(s, SSH_OPTIONS_HOST, "127.0.0.1");
	ssh_options_set(s, SSH_OPTIONS_PORT, &port);
	ssh_options_set(s, SSH_OPTIONS_USER, "vita");
	if (ssh_connect(s) != SSH_OK || ssh_userauth_password(s, NULL, argv[2]) != SSH_AUTH_SUCCESS)
		return 1;
	sftp = sftp_new(s);
	if (!sftp || sftp_init(sftp) != SSH_OK)
		return 1;
	sftp_free(sftp);
	ssh_disconnect(s);
	ssh_free(s);
	return 0;
}

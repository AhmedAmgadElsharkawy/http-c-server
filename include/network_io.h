#ifndef NETWORK_IO_H
#define NETWORK_IO_H

typedef struct {  
    char *req_method;
    char *req_path;
    char *req_version;
    long req_content_length;
    char *req_transfer_encoding;
    char *req_body;
} ParsedReq;

/**
 * @brief recv full message in the stream based socket.
 *
 * @param socketfd 
 *            the socket file descriptor
 * @param buf 
 *             buffer where the received request will be stored
 * @param buf_len
 *            length of the buf argumennt
 * @param parsed_req 
 *             structure populated with the parsed request fields.
 *             contains pointers into buf, so those pointers remain valid
 *             only while the buffer remains valid and its contents aren't overwritten.
 * @param msg
 *             receives a pointer to an error description when the function fails
 * 
 * @retval 1
 *         request receieved and parsed successfully
 * @retval 0
 *         client disconnected 
 * @retval -1
 *         error during the receiving
 * @retval -2
 *         timeout while waiting for the client
 * @retval -3
 *         bad request 
 */
int recv_all(int socketfd, char buf[], long buf_len, ParsedReq *parsed_req, char **msg);

/**
 * @brief
 *       guarantees sending the full given msg in stream based socket.
 *
 * @param socketfd
 *            the file descriptor of the socket.
 * @param buf
 *            points to the buffer of the msg to be sent.
 * @param buf_len
 *            specifies the length of the message in bytes.
 * @param msg
 *             receives pointer to an error description when the function fails 
 *
 * @retval 0
 *         error happened through sending.
 * @retval 1
 *         successfully sent.
 */
int send_all(int socketfd, char *buf, long buf_len, char **msg);

#endif

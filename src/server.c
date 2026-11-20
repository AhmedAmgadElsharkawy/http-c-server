#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <stdlib.h>
#include <err.h>
#include <string.h>
#include <stdbool.h>
#include <signal.h>
#include <limits.h>
#include <errno.h>

#define LISTEN_BACKLOG 20
#define MAX_RECV_BUFFER_LEN 10000


typedef struct {  
    char *req_method;
    char *req_path;
    char *req_version;
    long req_content_length;
    char *req_transfer_encoding;
    char *req_body;
} ParsedReq;

long recvtimeout(int s, char *buf, long len, int timeout, char **msg);
int recv_all(int socketfd, char buf[], long buf_len, ParsedReq *parsed_req, char **msg);
int send_all(int socketfd, char *buf, long buf_len, char **msg);
int parse_lnum(const char *s, long *out);

int main(int argc, char *argv[]){
    // stop the process from crashing when the connection is terminated 
    // while sending or receiving.
    signal(SIGPIPE, SIG_IGN); 

    if (argc != 2) {
        fprintf(stderr, "Usage: %s port\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    struct addrinfo hints, *result;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;    
    hints.ai_socktype = SOCK_STREAM; 
    hints.ai_flags = AI_PASSIVE;    

    // node = null + ai_passive = wildcard IP address for all interfaces (ethernet,wifi, local backloop)                    
    int s = getaddrinfo(NULL, argv[1], &hints, &result); 
    if (s != 0)
        err(EXIT_FAILURE, "getaddrinfo");

    int socketfd = socket(AF_INET, SOCK_STREAM, 0);
    if (socketfd == -1)
        err(EXIT_FAILURE, "socket");

    // Allow the server to reuse its local address when restarting,
    // even if previous connections are still in TIME_WAIT (os doesn't close socket immediately).
    int yes=1;
    setsockopt(socketfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    
    int bind_result = bind(socketfd, result->ai_addr, result->ai_addrlen);
    if(bind_result == -1)
        err(EXIT_FAILURE, "bind");

    // the socket now started listening to this port and ip (the os will not reject
    // the coming requests with these headers values and make the queue for this socket (backlog)). 
    // the os hadnles the queues for different sockets or services so the listening socket 
    // like the link to know which queue.
    int listen_result = listen(socketfd, LISTEN_BACKLOG);  
	if (listen_result == -1)
        err(EXIT_FAILURE, "listen");

    struct sockaddr_storage peer_addr; 
    socklen_t peer_addrlen = sizeof(peer_addr);

    int new_socketfd = -1;

    printf("server is listening to port: %s.....\n",argv[1]);

    while(1){ 
        // the connection socket listens to the incoming connections and the os put them in queue
        // the accept pop the first one and make new socket called client or connected socket 
        // (the listening socket just to grab them here) so we can listen to new connections 
        // coming when we deal with the current one.
        new_socketfd = accept(socketfd, (struct sockaddr *)&peer_addr, &peer_addrlen); 
        if (new_socketfd == -1)
            err(EXIT_FAILURE, "accept");
        
        char buf[MAX_RECV_BUFFER_LEN];
        ParsedReq parsed_req = {0};
        char *recv_msg = NULL;

        int recv_status = recv_all(new_socketfd, buf, MAX_RECV_BUFFER_LEN, &parsed_req, &recv_msg);
        if(recv_status <= 0){
            // to-do: handle different status and sent the msg to the client
            fprintf(stderr, "error: %s", recv_msg);
            close(new_socketfd);
            continue;
        }

        // We don't support persistent connections, so tell the client
        // to close the connection after receiving the response.
        char *response = NULL, *send_msg = NULL;
        if(strcmp(parsed_req.req_path, "/") != 0)
        {
            response = "HTTP/1.1 404 Not Found\r\n"
                "Content-Type: text/html\r\nContent-Length:91\r\nConnection: close\r\nAllow: GET\r\n\r\n"
                "<html><body><h1>404 Not Found</h1><p>The requested path does not exist.</p></body></html>\r\n";         
        } 
        else if(strcasecmp(parsed_req.req_method, "GET") != 0)
        {
            response = "HTTP/1.1 405 Method Not Allowed\r\n"
                "Content-Type: text/html\r\nContent-Length:119\r\nConnection: close\r\n\r\n"
                "<html><body><h1>405 method Not Allowed</h1><p>The method is not" 
                "allowed.</p><p>Allowed methods: GET</p></body></html>\r\n"; 
        }
        else
        {
            response = "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html\r\nContent-Length:40\r\nConnection: close\r\n\r\n"
                "<html><body><h1>HI!</h1></body></html>\r\n";
        }

        if (!send_all(new_socketfd, response, strlen(response), &send_msg)) {
            fprintf(stderr ,"sending response error: %s\n", send_msg);
        }

        close(new_socketfd);
    }
}

/*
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
 * */
int recv_all(int socketfd, char buf[], long buf_len, ParsedReq *parsed_req, char **msg){
    long counter = 0, remaining_content_length = 0, req_content_length = 0;
    char *req_headers_crlf_ptr = NULL, *req_method = NULL, *req_path = NULL, *req_version, *req_transfer_encoding = NULL;
    bool req_content_length_received = false, req_transfer_encoding_received= false;
    
    // keep reading (not guarantee the full msg come in one packet) the req 
    // until we read the full headers (found double clrf \r\n\r\n) 
    // using counter to trigger the read data length
    // http/1.1 is serial the client waits for the response before sending new request no two req concatinated.
    while(counter < buf_len && !req_headers_crlf_ptr){

        // used recv with timeout to fix infinite waiting for the client to send 
        long num_recv_bytes = recvtimeout(socketfd, buf + counter, buf_len - counter, 10, msg);
        if (num_recv_bytes <= 0) return num_recv_bytes;
        

        // detect the end of the headers by searching for the double clrf \r\n\r\n in the received packet
        // but take into account the last min(3, counter) chars from the previous packet
        // to solve division of the double clrf on two received packets for example: "\r\n\r" then "\n".
        if(counter < 3)
           req_headers_crlf_ptr = memmem(buf, counter + num_recv_bytes, "\r\n\r\n", 4);
        else
           req_headers_crlf_ptr = memmem(buf + counter - 3, num_recv_bytes + 3, "\r\n\r\n", 4);

        if(req_headers_crlf_ptr != NULL){
            // add null terminator at the end to stop the strtok from going to the body
            *req_headers_crlf_ptr = '\0';   
        
            // saver pointers used with strtok_r to point to the beginning of the next token
            char *req_buf_saver = NULL;
            char *req_line_saver = NULL;
            char *req_line = strtok_r(buf, "\r\n", &req_buf_saver);
            req_method = strtok_r(req_line, " ", &req_line_saver);
            req_path = strtok_r(NULL," ", &req_line_saver);
            req_version = strtok_r(NULL, " ", &req_line_saver);

            if (!req_line || !req_method || !req_path || !req_version) {
                *msg = "malformed request line";
                return -3;
            }
            if(strcasecmp(req_version, "HTTP/1.1") !=0){
                *msg = "unsupported version";
                return -3;
            }
            
            char *req_header = strtok_r(NULL, "\r\n", &req_buf_saver);

            while(req_header){
                // can't seperate the header and its value using strtok and ":" 
                // because date header value has colon and can't seperate using " " 
                // because strtok and space bc the header can be key:value or key: value1, value2
                char *colon = strchr(req_header, ':');
                if (!colon){
                    *msg = "Bad Request: no colon in the header";
                    return -3;
                }
                
                // Seperate the strings of the headers's key and its value.
                *colon = '\0';

                char *req_header_key   = req_header;
                char *req_header_value = colon + 1;

                // remove the whitespaces from the beginning of the value if exist
                while (*req_header_value == ' ' || *req_header_value == '\t') req_header_value++;

                if(strcasecmp(req_header_key, "Content-Length") == 0){ 
                    if(req_content_length_received){
                        *msg = "malformed headers: duplicate content length";
                        return -3;
                    }
                    if(!parse_lnum(req_header_value, &req_content_length)){
                        *msg = "invalid content length";
                        return -3;
                    }
                    req_content_length_received = true;
                }

                if(strcasecmp(req_header_key, "Transfer-Encoding") == 0){
                    if(req_transfer_encoding_received){
                        *msg = "malformed headers: duplicate transfer encoding";
                        return -3;
                    }
                    req_transfer_encoding = req_header_value;
                    req_transfer_encoding_received = true;
                }

                // move to the next header
                req_header = strtok_r(NULL, "\r\n", &req_buf_saver);
            }
        }
        counter += num_recv_bytes; 
    }

    // handle different errors
    if(req_headers_crlf_ptr == NULL){
        *msg = "req buffer overflow";
        return -3;
    }
    if(req_content_length_received && req_transfer_encoding_received){
        *msg = "bad request: CL and TE headers";
        return -3;
    } 
    if(req_transfer_encoding_received){
        *msg ="Not supported Transfer Encoding";
        return -3;
    }

    //handle partial received body with the headers
    remaining_content_length = req_content_length - (buf + counter - (req_headers_crlf_ptr + 4 ));

    // handle no enough space remained for the remaining body
    if(remaining_content_length > buf_len - counter){
        *msg = "req buf overflow"; 
        return -1;
    }

    // recv the remaining body
    while(remaining_content_length > 0){
        long num_recv_bytes = recvtimeout(socketfd, buf + counter, buf_len - counter, 10, msg);
        if (num_recv_bytes <= 0) return num_recv_bytes;
        counter += num_recv_bytes;
        remaining_content_length -= num_recv_bytes; 
    }

    // fill the returned result
    parsed_req->req_method = req_method;
    parsed_req->req_path = req_path;
    parsed_req->req_version = req_version;
    parsed_req->req_content_length = req_content_length;
    parsed_req->req_transfer_encoding = req_transfer_encoding;
    if(req_content_length > 0)
        parsed_req->req_body = req_headers_crlf_ptr + 4; 

    return 1;
}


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
 * */

int send_all(int socketfd, char *buf, long buf_len, char **msg){
    long total_sent = 0;       
    long bytes_left = buf_len;

    // ensure the full message is sent.
    while(bytes_left > 0){   
        long num_sent_bytes = send(socketfd, buf + total_sent, bytes_left, 0);
        if(num_sent_bytes == -1){
            *msg = strerror(errno);
            return 0; 
        }

        total_sent += num_sent_bytes;
        bytes_left -= num_sent_bytes;
    }

    return 1;
}

/**
 * @brief 
 *       receive the data coming on given socket with timeout to solve
 *       infinite waiting problem if the client disconnected for example. 
 *       
 * @param fd
 *       socket file descriptor to receive from.
 * @param buf
 *            buffer where the received request will be stored.
 * @param len
 *            the maximum length of the buf argument.
 * @param timeout
 *            the time we wait before terminating the waiting for incoming data.
 * @param msg
 *             receives pointer to an error description when the function fails
 * 
 * @retval >0
 *         data received successfuly
 * @retval 0
 *         client disconnected 
 * @retval -1
 *         error during the receiving
 * @retval -2
 *         timeout while waiting for the client
 * */
long recvtimeout(int fd, char *buf, long len, int timeout, char **msg)
{
    fd_set fds;
    int n;
    struct timeval tv;

    FD_ZERO(&fds);
    FD_SET(fd, &fds);

    tv.tv_sec = timeout;
    tv.tv_usec = 0;

    n = select(fd+1, &fds, NULL, NULL, &tv); 
    if (n == 0){
        *msg = "Recv timeout";
        return-2;
    }
    if (n ==-1){ 
        *msg = strerror(errno);
        return-1;     
    }

    long num_recv_bytes = recv(fd, buf, len, 0);
    if (num_recv_bytes <= 0) {
        if(num_recv_bytes == 0) *msg = "Client disconnected";
        else if(num_recv_bytes == -1) *msg = strerror(errno);
    }

    return num_recv_bytes;
}


/**
 * @brief 
 *      it parses string to long and detect the invalid char, empty space or overflow if there
 *
 * @param s
 *            the string to be parsed
 * @param out
 *             pointer to the number after being parsed
 *
 * @retval 0
 *         for invalid char, empty space or overflow
 * @retval 1
 *         parsing is done successfully
 * */

int parse_lnum(const char *s, long *out)
{

    if (s == NULL || *s == '\0')
        return 0;

    long v = 0;

    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return 0; 

        long d = *p - '0';

        // check overflow
        if (v > (LONG_MAX - d) / 10)
            return 0; 

        v = v * 10 + d;
    }

    *out = v;
    return 1;
}

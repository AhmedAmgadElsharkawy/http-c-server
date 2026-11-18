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
    char *msg;
} ParsedReq;

long recvtimeout(int s, char *buf, long len, int timeout, char **msg);
int recv_all(int socketfd, char buf[], long buf_len, ParsedReq *parsed_req);
int send_all(int socketfd, char *msg, long msg_len);
int parse_lnum(const char *s, long *out);

int main(int argc, char *argv[]){
    signal(SIGPIPE, SIG_IGN); //stop the process from crashing when the connection is terminated while sending or receiving and just return error or -1

    if (argc != 2) {
        fprintf(stderr, "Usage: %s port\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    struct addrinfo hints, *result;
    memset(&hints, 0, sizeof(hints)); // reset it to zero to remove the garbage values may exist
    hints.ai_family = AF_INET;    // Allow IPv4
    hints.ai_socktype = SOCK_STREAM; // TCP
    hints.ai_flags = AI_PASSIVE;    // node = null + ai_passive = wildcard IP address for all interfaces (ethernet,wifi, local backloop)
                                    
    int s = getaddrinfo(NULL, argv[1], &hints, &result); // result points to the head of a linked list of addresses matching the hints
    if (s != 0)
        err(EXIT_FAILURE, "getaddrinfo"); // print error message and terminate the program  

    int socketfd = socket(AF_INET, SOCK_STREAM, 0); // file descriptor
    if (socketfd == -1)
        err(EXIT_FAILURE, "socket");

    int yes=1;
    setsockopt(socketfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes); //fix already in use error message
    
    int bind_result = bind(socketfd, result->ai_addr, result->ai_addrlen); //bind and reserve the ip and port to the socket
    if(bind_result == -1)
        err(EXIT_FAILURE, "bind");

    int listen_result = listen(socketfd, LISTEN_BACKLOG);  
    /* the socket now started listening to this port and ip (the os will not reject the coming requests with these headers values and make the queue for this socket (backlog)). the os hadnles the queues for different sockets or services so the listening socket like the link to know which queue*/
	if (listen_result == -1)
        err(EXIT_FAILURE, "listen");

    struct sockaddr_storage peer_addr; 
    socklen_t peer_addrlen = sizeof(peer_addr);

    int new_socketfd = -1;

    printf("server is listening to port: %s.....\n",argv[1]);
    while(1){  
        new_socketfd = accept(socketfd, (struct sockaddr *)&peer_addr, &peer_addrlen); 
         /* the connection socket listening to the incoming connections and the os put them in queue the accept pop the first one and make new socket called client or connected socket (the listening socket just to grab them here) so we can listen to new connections coming when we deal with the current one add 
        peer_addr is filled by the function with the incoming source addressi
        peer_addr argument is built to be struct sockadd but it is small and overflow with ipv6 so we use the so    struct sockaddr_storage and cast it with the given peer_addrlen*/
        // http/1.1 is serial the client waits for the response before sending new request
        if (new_socketfd == -1)
            err(EXIT_FAILURE, "accept");
        
        char buf[MAX_RECV_BUFFER_LEN];
        ParsedReq parsed_req = {0};
        int recv_status = recv_all(new_socketfd, buf, MAX_RECV_BUFFER_LEN, &parsed_req);
        if(recv_status <= 0){
            // to-do: handle different status
            printf("error: %s", parsed_req.msg); // send the msg to the client 
            close(new_socketfd);
            continue;
        }

        char *res_status_line;
        char res_headers[100];
        char *res_body;
        if(strcmp(parsed_req.req_path, "/") != 0){ //path is case sensitive but the method is insensitive
            res_status_line = "HTTP/1.1 404 Not Found\r\n";
            res_body = "<html><body><h1>404 Not Found</h1><p>The requested path does not exist.</p></body></html>\r\n";
            snprintf(res_headers, sizeof(res_headers),"Content-Type: text/html\r\nContent-Length:%zu\r\nConnection: close\r\nAllow: GET\r\n\r\n", strlen(res_body)); //without content type and with persistent connection of http/1,1, the client wait until the connection closed below
        } else if(strcasecmp(parsed_req.req_method, "GET") != 0){
            res_status_line = "HTTP/1.1 405 Method Not Allowed\r\n";
            res_body = "<html><body><h1>405 method Not Allowed</h1><p>The method is not allowed.</p><p>Allowed methods: GET</p></body></html>\r\n"; 
            snprintf(res_headers, sizeof(res_headers),"Content-Type: text/html\r\nContent-Length:%zu\r\nConnection: close\r\n\r\n", strlen(res_body));
        }
        else{
            res_status_line = "HTTP/1.1 200 OK\r\n"; // as we use http/1.1 the default that the connection keep alive so the browser will think it is still alive and send the tcp packets which can trigger and false him that there is an error not conncetion closed so we had to add connection close header if we will close it after the req res cycle finish
            res_body = "<html><body><h1>HI!</h1></body></html>\r\n";
            snprintf(res_headers, sizeof(res_headers),"Content-Type: text/html\r\nContent-Length:%zu\r\nConnection: close\r\n\r\n", strlen(res_body));
        }


        if(!send_all(new_socketfd, res_status_line, strlen(res_status_line))){
            printf("error: sending res status line failed");
            close(new_socketfd);
        }
        if(!send_all(new_socketfd, res_headers, strlen(res_headers))){
            printf("error: sending res headers failed");
            close(new_socketfd);
        }

        if(!send_all(new_socketfd, res_body, strlen(res_body))){
            printf("sending res body failed");
            close(new_socketfd);
        }

        //close fucntion starts the process of shutdown the socket 
        //the os doen't destroy it immediately just put it in TIME_WAIT state for about a minute to avoid the new process use this port receive old packets were still coming
        //using setsockopt with SO_REUSEADDR solves this and make the new socket bypass and take teh port immediately 
        //the os do this auto also when the program is stopped as the err() functions triggers so no need for the close(socketfd)
        //it also send tcp fin to the client to end the tcp connection but the browser itself only understand http so it thinks the tcp connection cut due to crash so we use connection close header to prepare it
        close(new_socketfd);
    }
}



// (0) -> client disconnected, (-1) -> error, (-2) -> timeout, (-3)-> bad request
int recv_all(int socketfd, char buf[], long buf_len, ParsedReq *parsed_req){
    long counter = 0, remaining_content_length = 0, req_content_length = 0;
    char *req_headers_crlf_ptr = NULL, *req_method = NULL, *req_path = NULL, *req_version, *req_transfer_encoding = NULL;
    bool req_content_length_received = false, req_transfer_encoding_received= false;
    
    while(counter < buf_len && !req_headers_crlf_ptr){
        //the second arg is generic pointer (any type). this fucntion to get the data out of the socket file.
        //recv tries to grab as much data as it can from the socket buffer
        // recv waits until there is at least one byte there to grab in the buffer and returns the min(data_rec, our_buf_remaining_size) immediately and doesn't wait the full message
        // the message can come on two tcp segments so this code will fail must be while loop 
        // to know when to stop make while loop of recv until there is CRLF (\r\n\r\n) received in the chunk
        // what before this CRLF is the headers read the content-length to know the remaining
        char *recv_msg = NULL;
        long num_recv_bytes = recvtimeout(socketfd, buf + counter, buf_len - counter, 10, &recv_msg);
        if (num_recv_bytes <= 0) {
            parsed_req->msg = recv_msg;
            return num_recv_bytes;
        }

        if(counter < 3)
           req_headers_crlf_ptr = memmem(buf, counter + num_recv_bytes, "\r\n\r\n", 4);
        else
           req_headers_crlf_ptr = memmem(buf + counter - 3, num_recv_bytes + 3, "\r\n\r\n", 4);
        if(req_headers_crlf_ptr != NULL){
            // get content-length and recv the remaining reqi
            *req_headers_crlf_ptr = '\0';   //to stop the strtok from going to the body
        
            char *req_buf_saver = NULL;
            char *req_line_saver = NULL;
            char *req_line = strtok_r(buf, "\r\n", &req_buf_saver);
            req_method = strtok_r(req_line, " ", &req_line_saver);
            req_path = strtok_r(NULL," ", &req_line_saver);
            req_version = strtok_r(NULL, " ", &req_line_saver);

            if (!req_line || !req_method || !req_path || !req_version) {
                parsed_req->msg = "malformed request line";
                return -3;
            }
            if(strcasecmp(req_version, "HTTP/1.1") !=0){
                parsed_req->msg = "unsupported version";
                return -3;
            }
            
            char *req_header = strtok_r(NULL, "\r\n", &req_buf_saver);
            while(req_header){
                char *colon = strchr(req_header, ':'); //cann't sep using strtok and ":" because date header value has colon and can't seperate using " " because strtok and space bc the header can be key:value or key: value1, value2
                if (!colon){
                    // To-Do: better send error and close the connection and continue to accept next reqs
                    parsed_req->msg = "Bad Request: no colon in the header";
                    return -3;
                }
                *colon = '\0';
                char *req_header_key   = req_header;
                char *req_header_value = colon + 1;
                while (*req_header_value == ' ' || *req_header_value == '\t') req_header_value++;
                if(strcasecmp(req_header_key, "Content-Length") == 0){ 
                    if(req_content_length_received){
                        parsed_req->msg = "malformed headers: duplicate content length";
                        return -3;
                    }
                    if(!parse_lnum(req_header_value, &req_content_length)){
                        parsed_req->msg = "invalid content length";
                        return -3;
                    }
                    req_content_length_received = true;
                }
                if(strcasecmp(req_header_key, "Transfer-Encoding") == 0){
                    if(req_transfer_encoding_received){
                        parsed_req->msg = "malformed headers: duplicate transfer encoding";
                        return -3;
                    }
                    req_transfer_encoding = req_header_value;
                    req_transfer_encoding_received = true;
                }
                req_header = strtok_r(NULL, "\r\n", &req_buf_saver);
            }
        }
        counter += num_recv_bytes; 
    }

    if(req_headers_crlf_ptr == NULL){
        parsed_req->msg = "req buf overflow";
        return -3;
    }
    if(req_content_length_received && req_transfer_encoding_received){
        parsed_req->msg = "bad request: CL and TE headers";
        return -3;
    } 
    if(req_transfer_encoding_received){
        parsed_req->msg ="Not supported Transfer Encoding";
        return -3;
    }


    remaining_content_length = req_content_length - (buf + counter - (req_headers_crlf_ptr + 4 )); //handle partial received body with the headers
    if(remaining_content_length > buf_len - counter){ //no enough space for the body
        parsed_req->msg = "req buf overflow"; 
        return -1;
    }

    while(remaining_content_length > 0){
        char *recv_msg = NULL;
        long num_recv_bytes = recvtimeout(socketfd, buf + counter, buf_len - counter, 10, &recv_msg);
        if (num_recv_bytes <= 0) {
            parsed_req->msg = recv_msg;
            return num_recv_bytes;
        }
        counter += num_recv_bytes;
        remaining_content_length -= num_recv_bytes; 
    }

    parsed_req->req_method = req_method;
    parsed_req->req_path = req_path;
    parsed_req->req_version = req_version;
    parsed_req->req_content_length = req_content_length;
    parsed_req->req_transfer_encoding = req_transfer_encoding;
    if(req_content_length > 0)
        parsed_req->req_body = req_headers_crlf_ptr + 4; 
    return 1;
}


int send_all(int socketfd, char *msg, long msg_len){
    long total_sent = 0;       
    long bytes_left = msg_len;
    while(bytes_left > 0){   
        long num_sent_bytes = send(socketfd, msg + total_sent, bytes_left, 0);
        if(num_sent_bytes == -1){
            return 0; 
        }
        total_sent += num_sent_bytes;
        bytes_left -= num_sent_bytes;
    }
    return 1;
}

// -1 -> error in erno, 0-> client disconnected, -2 -> timeout
long recvtimeout(int s, char *buf, long len, int timeout, char **msg)
{
    fd_set fds; //A collection (or set) of file descriptors that to monitor simultaneously.
    int n;
    struct timeval tv;
    // set up the file descriptor set
    FD_ZERO(&fds); // empty the file descriptors set
    FD_SET(s, &fds); // add the file descriptor
    // set up the struct timeval for the timeout
    tv.tv_sec = timeout;
    tv.tv_usec = 0;
    // wait until timeout or data received
    n = select(s+1, &fds, NULL, NULL, &tv); // watch and select the ready fd if there is no one responed in tv time interval stop it
    if (n == 0){
        *msg = "Recv timeout";
        return-2;
    }// timeout!
    if (n ==-1){ 
        *msg = strerror(errno);
        return-1;     
    }
    long num_recv_bytes = recv(s, buf, len, 0);
    if (num_recv_bytes <= 0) {
        if(num_recv_bytes == 0) *msg = "Client disconnected";
        else if(num_recv_bytes == -1) *msg = strerror(errno);
    }
    return num_recv_bytes;
}


int parse_lnum(const char *s, long *out)
{
    long v = 0;
    if (s == NULL || *s == '\0')
        return 0;                     // empty is not a number
    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return 0;                 // ANY other char -> invalid 
        long d = *p - '0';
        if (v > (LONG_MAX - d) / 10)
            return 0;                 // overflow -> invalid 
        v = v * 10 + d;
    }
    *out = v;
    return 1;
}

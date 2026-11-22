#include "network_io.h"
#include "utils.h"

#include <err.h>
#include <netdb.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define LISTEN_BACKLOG 20
#define MAX_RECV_BUFFER_LEN 10000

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
        if (recv_status <= 0) {
            fprintf(stderr, "error: %s\n", recv_msg);

            char *err_response = NULL;
            if (recv_status == -3) {
                err_response =
                    "HTTP/1.1 400 Bad Request\r\n"
                    "Content-Type: text/html\r\n"
                    "Content-Length: 92\r\n"
                    "Connection: close\r\n\r\n"
                    "<html><body><h1>400 Bad Request</h1><p>Malformed or invalid HTTP request.</p></body></html>\r\n";
            } else if (recv_status == -2) {
                err_response =
                    "HTTP/1.1 408 Request Timeout\r\n"
                    "Content-Type: text/html\r\n"
                    "Content-Length: 85\r\n"
                    "Connection: close\r\n\r\n"
                    "<html><body><h1>408 Request Timeout</h1><p>Timed out waiting for request.</p></body></html>\r\n";
            } else if (recv_status == -1) {
                err_response =
                    "HTTP/1.1 500 Internal Server Error\r\n"
                    "Content-Type: text/html\r\n"
                    "Content-Length: 91\r\n"
                    "Connection: close\r\n\r\n"
                    "<html><body><h1>500 Internal Server Error</h1><p>Failed to read request.</p></body></html>\r\n";
            }

            if (err_response != NULL) {
                char *send_msg = NULL;
                if (!send_all(new_socketfd, err_response, strlen(err_response), &send_msg)) {
                    fprintf(stderr, "sending error response failed: %s\n", send_msg);
                }
            }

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









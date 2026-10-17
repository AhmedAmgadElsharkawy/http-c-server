#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>

#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>

#include <stdlib.h>
#include <err.h>
#include <string.h>

#define LISTEN_BACKLOG 20
#define MAX_RECV_BUFFER_LEN 1000

int main(int argc, char *argv[]){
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
        err(EXIT_FAILURE, "getaddrinfo");   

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

    int new_socketfd = accept(socketfd, (struct sockaddr *)&peer_addr, &peer_addrlen); 
     /* the connection socket listening to the incoming connections and the os put them in queue the accept pop the first one and make new socket called client or connected socket (the listening socket just to grab them here) so we can listen to new connections coming when we deal with the current one add 
    peer_addr is filled by the function with the incoming source addressi
    peer_addr argument is built to be struct sockadd but it is small and overflow with ipv6 so we use the so    struct sockaddr_storage and cast it with the given peer_addrlen*/
    if (new_socketfd == -1)
        err(EXIT_FAILURE, "accept");
    
    char buf[MAX_RECV_BUFFER_LEN];
    int num_recv_bytes = recv(new_socketfd, buf, MAX_RECV_BUFFER_LEN, 0); //the second arg is generic pointer (any type). this fucntion to get the data out of the socket file.
                                                                            

     
    char *req_method = strtok(buf," ");
    char *req_path = strtok(NULL," ");
    printf("%s", req_method);
    printf("%s", req_path);








    //close fucntion starts the process of shutdown the socket 
    //the os doen't destroy it immediately just put it in TIME_WAIT state for about a minute to avoid the new process use this port receive old packets were still coming
    //using setsockopt with SO_REUSEADDR solves this and make the new socket bypass and take teh port immediately 
    close(new_socketfd);
    close(socketfd);
}

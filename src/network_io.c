#include "network_io.h"
#include "utils.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>

/**
 * @brief 
 *       internal helper fucntion that receives the data 
 *       coming on given socket with timeout to solve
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
 */
static long recv_timeout(int fd, char *buf, long len, int timeout, char **msg)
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
        long num_recv_bytes = recv_timeout(socketfd, buf + counter, buf_len - counter, 10, msg);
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
        long num_recv_bytes = recv_timeout(socketfd, buf + counter, buf_len - counter, 10, msg);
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

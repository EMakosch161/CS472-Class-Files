/*
 * NTP Client - Network Programming Assignment
 * 
 * This program implements a simple NTP (Network Time Protocol) client that:
 * 1. Connects to an NTP server (default: pool.ntp.org)
 * 2. Sends a time synchronization request
 * 3. Processes the server's response
 * 4. Calculates time offset and network delay
 * 
 * LEARNING OBJECTIVES:
 * - Understanding binary protocol data units (PDUs)
 * - Working with packed C structures for network protocols
 * - Handling network byte order (htonl/ntohl)
 * - Time representation and conversion
 * - Basic network time synchronization concepts
 * 
 * COMPILE: make
 * RUN:     ./ntp-client
 *          ./ntp-client -s time.nist.gov
 *          ./ntp-client -s localhost -p 12300   (local test server on port 12300)
 * 
 * STUDENT INSTRUCTIONS:
 * Complete all functions marked with "STUDENT TODO" below.
 * Follow the implementation order suggested in the header file.
 * Refer to the detailed comments for guidance on each function.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/time.h>
#include <time.h>
#include <errno.h>
#include <math.h>
#include "ntp-protocol.h"

// Default NTP servers - you can test with different ones!
#define DEFAULT_NTP_SERVER "pool.ntp.org"
#define TIMEOUT_SECONDS 5

// UDP port to query (-p option). Public servers always use 123; another
// port is only useful with a local test server.
static uint16_t g_ntp_port = NTP_PORT;

/*
 * =============================================================================
 * PROVIDED FUNCTIONS - NETWORKING AND PROGRAM STRUCTURE
 * These functions handle the network communication and program flow.
 * Students should NOT modify these functions.
 * =============================================================================
 */

// Main function - handles command line arguments and starts the NTP query
int main(int argc, char* argv[]) {
    char* ntp_server = DEFAULT_NTP_SERVER;
    
    // Parse command line arguments
    int opt;
    while ((opt = getopt(argc, argv, "s:p:hd")) != -1) {
        switch (opt) {
            case 's':
                ntp_server = optarg;
                break;
            case 'p': {
                long port = strtol(optarg, NULL, 10);
                if (port < 1 || port > 65535) {
                    fprintf(stderr, "Invalid port: %s\n", optarg);
                    return 1;
                }
                g_ntp_port = (uint16_t)port;
                break;
            }
            case 'd':
                // Debug mode - demonstrate epoch conversion
                printf("=== DEBUG MODE ===\n");
                demonstrate_epoch_conversion();
                printf("\n");
                break;
            case 'h':
                usage(argv[0]);
                return 0;
            default:
                usage(argv[0]);
                return 1;
        }
    }
    
    printf("Querying NTP server: %s\n", ntp_server);
    
    // Resolve hostname to IP address
    char server_ip[INET_ADDRSTRLEN];
    if (resolve_hostname(ntp_server, server_ip) < 0) {
        fprintf(stderr, "Failed to resolve hostname: %s\n", ntp_server);
        return 1;
    }
    
    printf("Server IP: %s\n", server_ip);
    
    // Query the NTP server
    int result = query_ntp_server(ntp_server, server_ip);
    return result;
}

// Print usage information
void usage(const char* progname) {
    printf("Usage: %s [-s server] [-p port] [-d] [-h]\n", progname);
    printf("\nOptions:\n");
    printf("  -s server    NTP server to query (default: %s)\n", DEFAULT_NTP_SERVER);
    printf("  -p port      UDP port (default: %d; only for a local test server)\n", NTP_PORT);
    printf("  -d           Debug mode - show epoch conversion example\n");
    printf("  -h           Show this help\n");
    printf("\nExamples:\n");
    printf("  %s\n", progname);
    printf("  %s -s time.nist.gov\n", progname);
    printf("  %s -s pool.ntp.org\n", progname);
    printf("  %s -d\n", progname);
}

// Resolve hostname to IP address using DNS
int resolve_hostname(const char* hostname, char* ip_str) {
    struct hostent* host_entry = gethostbyname(hostname);
    if (host_entry == NULL) {
        return -1;
    }
    
    struct in_addr addr;
    memcpy(&addr, host_entry->h_addr_list[0], sizeof(struct in_addr));
    strcpy(ip_str, inet_ntoa(addr));
    
    return 0;
}

// Create UDP socket with appropriate timeout settings
int create_udp_socket() {
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return -1;
    }
    
    // Set timeout for receive operations
    struct timeval timeout;
    timeout.tv_sec = TIMEOUT_SECONDS;
    timeout.tv_usec = 0;
    
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        perror("setsockopt");
        close(sockfd);
        return -1;
    }
    
    return sockfd;
}

// Send NTP request packet over UDP
int send_ntp_request(int sockfd, const struct sockaddr_in* server_addr, 
                     const ntp_packet_t* packet) {
    ssize_t sent = sendto(sockfd, packet, sizeof(ntp_packet_t), 0,
                         (struct sockaddr*)server_addr, sizeof(struct sockaddr_in));
    
    if (sent != sizeof(ntp_packet_t)) {
        perror("sendto");
        return -1;
    }
    
    return 0;
}

// Receive NTP response packet over UDP
int recv_ntp_response(int sockfd, ntp_packet_t* packet) {
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    
    ssize_t received = recvfrom(sockfd, packet, sizeof(ntp_packet_t), 0,
                               (struct sockaddr*)&from_addr, &from_len);
    
    if (received < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            fprintf(stderr, "NTP request timed out\n");
        } else {
            perror("recvfrom");
        }
        return -1;
    }
    
    if (received != sizeof(ntp_packet_t)) {
        fprintf(stderr, "Received incomplete NTP packet: %zd bytes\n", received);
        return -1;
    }
    
    return 0;
}

/*
 * Check that a response really answers OUR request before trusting any of
 * its timestamps. UDP has no connection to do this for us. Returns 0 if the
 * response is usable, -1 otherwise.
 *
 * - Mode must be 4 (server).
 * - The origin timestamp must echo the transmit timestamp we sent (T1).
 *   This is how an NTP client matches a reply to its request: a stale reply
 *   or a spoofed one will not contain our exact T1.
 * - Stratum 0 in a response is a "kiss-o'-death": the server is refusing
 *   service, and the reference ID holds a 4-letter code such as RATE.
 * - LI = 3 or stratum 16 means the server's own clock is not synchronized.
 *
 * Both packets must already be in host byte order.
 */
int validate_ntp_response(const ntp_packet_t* request, const ntp_packet_t* response) {
    if (!request || !response) {
        return -1;
    }
    if (GET_NTP_MODE(response) != NTP_MODE_SERVER) {
        fprintf(stderr, "Rejecting response: mode %u, expected %d (server)\n",
                GET_NTP_MODE(response), NTP_MODE_SERVER);
        return -1;
    }
    if (response->orig_time.seconds != request->xmit_time.seconds ||
        response->orig_time.fraction != request->xmit_time.fraction) {
        fprintf(stderr, "Rejecting response: origin timestamp does not match the "
                        "transmit timestamp we sent (stale or spoofed reply?)\n");
        fprintf(stderr, "  Hint: check that ntp_to_host() converts orig_time.\n");
        return -1;
    }
    if (response->stratum == 0) {
        char code[5] = {0};
        uint32_t id = htonl(response->reference_id);
        memcpy(code, &id, 4);
        fprintf(stderr, "Rejecting response: kiss-o'-death from server (code %s)\n", code);
        return -1;
    }
    if (GET_NTP_LI(response) == NTP_LI_UNSYNC || response->stratum >= 16) {
        fprintf(stderr, "Rejecting response: server clock is not synchronized\n");
        return -1;
    }
    return 0;
}

// Main NTP query function - coordinates the entire NTP exchange
int query_ntp_server(const char* server_name, const char* ip_str) {
    // Create UDP socket
    int sockfd = create_udp_socket();
    if (sockfd < 0) {
        return -1;
    }
    
    // Set up server address
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(g_ntp_port);
    if (inet_pton(AF_INET, ip_str, &server_addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid IP address: %s\n", ip_str);
        close(sockfd);
        return -1;
    }
    
    printf("Connecting to %s (%s) on port %d\n", server_name, ip_str, g_ntp_port);
    
    // Build NTP request packet
    ntp_packet_t request_packet;
    if (build_ntp_request(&request_packet) < 0) {
        fprintf(stderr, "Failed to build NTP request\n");
        close(sockfd);
        return -1;
    }
    
    // Send a network-byte-order COPY right away. Keeping request_packet in
    // host order lets us print and validate it later, and sending before
    // printing keeps printing time out of the measured delay.
    ntp_packet_t wire_packet = request_packet;
    ntp_to_net(&wire_packet);
    printf("\nSending NTP request...\n");
    if (send_ntp_request(sockfd, &server_addr, &wire_packet) < 0) {
        fprintf(stderr, "Failed to send NTP request\n");
        close(sockfd);
        return -1;
    }
    
    // Receive NTP response
    ntp_packet_t response_packet;
    if (recv_ntp_response(sockfd, &response_packet) < 0) {
        fprintf(stderr, "Failed to receive NTP response\n");
        close(sockfd);
        return -1;
    }

    // FIRST thing to do is get receive time (T4) for accurate timing
    ntp_timestamp_t recv_time;
    get_current_ntp_time(&recv_time);
    
    // The request was sent before anything was printed; show it now
    print_ntp_packet_info(&request_packet, "Request", IS_REQUEST);

    // Convert the response to host byte order for processing
    ntp_to_host(&response_packet);

    printf("\nReceived NTP response from %s!\n", server_name);
    print_ntp_packet_info(&response_packet, "Response", IS_RESPONSE);

    // Make sure this response really answers our request
    if (validate_ntp_response(&request_packet, &response_packet) < 0) {
        close(sockfd);
        return -1;
    }
    
    // Calculate time offset and delay using NTP algorithm
    ntp_result_t result;
    if (calculate_ntp_offset(&request_packet, &response_packet, &recv_time, &result) < 0) {
        fprintf(stderr, "Failed to calculate time offset\n");
        close(sockfd);
        return -1;
    }
    
    printf("\n=== NTP Time Synchronization Results ===\n");
    printf("Server: %s\n", server_name);
    print_ntp_results(&result);
    
    close(sockfd);
    return 0;
}

/*
 * =============================================================================
 * DEBUGGING HELPER FUNCTIONS - PROVIDED FOR STUDENT USE
 * =============================================================================
 */

// Debug function to show bit field breakdown
void debug_print_bit_fields(const ntp_packet_t* packet) {
    uint8_t li = GET_NTP_LI(packet);
    uint8_t vn = GET_NTP_VN(packet);  
    uint8_t mode = GET_NTP_MODE(packet);
    
    printf("DEBUG: li_vn_mode byte = 0x%02X\n", packet->li_vn_mode);
    printf("  Leap Indicator = %d\n", li);
    printf("  Version = %d\n", vn);
    printf("  Mode = %d\n", mode);
    printf("  Binary breakdown: LI=%d%d VN=%d%d%d Mode=%d%d%d\n",
           (li >> 1) & 1, li & 1,
           (vn >> 2) & 1, (vn >> 1) & 1, vn & 1,
           (mode >> 2) & 1, (mode >> 1) & 1, mode & 1);
}

// Demonstration function for epoch conversion
void demonstrate_epoch_conversion(void) {
    // Get current time
    struct timeval tv;
    gettimeofday(&tv, NULL);
    
    uint32_t unix_seconds = tv.tv_sec;
    uint32_t ntp_seconds = unix_seconds + NTP_EPOCH_OFFSET;
    
    printf("=== EPOCH CONVERSION EXAMPLE ===\n");
    printf("Current Unix time: %u seconds since 1970\n", unix_seconds);
    printf("Same time in NTP:  %u seconds since 1900\n", ntp_seconds);
    printf("Difference:        %u seconds (70 years)\n", (uint32_t)NTP_EPOCH_OFFSET);
    printf("Human readable:    %s", ctime((time_t*)&tv.tv_sec));
    printf("Valid NTP range:   ~3.9-4.0 billion seconds (mid-2020s)\n");
    printf("Valid Unix range:  ~1.7-1.8 billion seconds (mid-2020s)\n");
}

/*
 * =============================================================================
 * STUDENT IMPLEMENTATION SECTION
 * Complete the functions below according to the specifications.
 * Follow the implementation order suggested in the header file.
 * =============================================================================
 */

/*
 * GROUP 1: TIME CONVERSION FUNCTIONS
 * These functions handle time format conversions between system time and NTP time.
 */

//STUDENT TODO
// Get current system time and convert to NTP timestamp format
void get_current_ntp_time(ntp_timestamp_t *ntp_ts){
    struct timeval current_time;
    gettimeofday(&current_time, NULL);

    uint64_t secs= current_time.tv_sec;
    uint64_t frac= current_time.tv_usec;

    secs= secs + NTP_EPOCH_OFFSET;
    frac= (frac * NTP_FRACTION_SCALE) / USEC_INCREMENTS;

    ntp_ts->seconds= (uint32_t)secs;
    ntp_ts->fraction= (uint32_t)frac;
}

//STUDENT TODO
//Convert NTP timestamp to human-readable string
void ntp_time_to_string(const ntp_timestamp_t *ntp_ts, char *buffer, size_t buffer_size, int local) {
    time_t unix_secs= (time_t)ntp_ts->seconds;
    uint64_t micro_secs= ntp_ts->fraction;
    struct tm *calendar_time;

    unix_secs= unix_secs - (time_t)NTP_EPOCH_OFFSET;
    micro_secs= (micro_secs * USEC_INCREMENTS) / NTP_FRACTION_SCALE;

    if (local == LOCAL_TIME){ calendar_time= localtime(&unix_secs); } 
    else { calendar_time= gmtime(&unix_secs);  }

    if (calendar_time == NULL){
        snprintf(buffer, buffer_size, "INVALID_TIME");

        return;
    }

    snprintf(
        buffer, buffer_size,
        "%04d-%02d-%02d %02d:%02d:%02d.%06u",
        calendar_time->tm_year + 1900,
        calendar_time->tm_mon + 1,
        calendar_time->tm_mday,
        calendar_time->tm_hour,
        calendar_time->tm_min,
        calendar_time->tm_sec,
        (unsigned int)micro_secs);
}

//STUDENT TODO
//Convert NTP timestamp to double for mathematical operations
double ntp_time_to_double(const ntp_timestamp_t* timestamp) {
    double secs= timestamp->seconds;
    double frac= timestamp->fraction;

    frac= frac / NTP_FRACTION_SCALE;

    return secs + frac;
}

//STUDENT TODO
//Print NTP timestamp with descriptive label
void print_ntp_time(const ntp_timestamp_t *ts, const char* label, int local){
    char time_buffer[TIME_BUFF_SIZE];

    if (ts->seconds == 0 && ts->fraction == 0){
        printf("%s: 0 (not set)\n", label);

        return;
    }

    ntp_time_to_string(ts, time_buffer, sizeof(time_buffer), local);

    if (local == LOCAL_TIME) { printf("%s: %s (Local Time)\n", label, time_buffer); }
    else { printf("%s: %s (UTC)\n", label, time_buffer); }
}

/*
 * GROUP 2: NETWORK BYTE ORDER FUNCTIONS
 * These functions handle conversion between host and network byte order.
 * Network protocols require big-endian byte order regardless of host architecture.
 */

//STUDENT TODO
//Convert NTP timestamp from host to network byte order
void ntp_ts_to_net(ntp_timestamp_t* timestamp){
    timestamp->seconds= htonl(timestamp->seconds);
    timestamp->fraction= htonl(timestamp->fraction);
}

//STUDENT TODO
// Convert NTP timestamp from network to host byte order
void ntp_ts_to_host(ntp_timestamp_t* timestamp){
    timestamp->seconds= ntohl(timestamp->seconds);
    timestamp->fraction= ntohl(timestamp->fraction);
}

//STUDENT TODO
//Convert entire NTP packet from host to network byte order
void ntp_to_net(ntp_packet_t* packet){
    packet->root_delay= htonl(packet->root_delay);
    packet->root_dispersion= htonl(packet->root_dispersion);
    packet->reference_id= htonl(packet->reference_id);

    ntp_ts_to_net(&packet->ref_time);
    ntp_ts_to_net(&packet->orig_time);
    ntp_ts_to_net(&packet->recv_time);
    ntp_ts_to_net(&packet->xmit_time);
}

//STUDENT TODO
// Convert entire NTP packet from network to host byte order
void ntp_to_host(ntp_packet_t* packet){
    packet->root_delay= ntohl(packet->root_delay);
    packet->root_dispersion= ntohl(packet->root_dispersion);
    packet->reference_id= ntohl(packet->reference_id);

    ntp_ts_to_host(&packet->ref_time);
    ntp_ts_to_host(&packet->orig_time);
    ntp_ts_to_host(&packet->recv_time);
    ntp_ts_to_host(&packet->xmit_time);
}

/*
 * GROUP 3: NTP PACKET CONSTRUCTION
 * These functions build NTP protocol packets according to RFC specifications.
 */

//STUDENT TODO
 // Build NTP client request packet
int build_ntp_request(ntp_packet_t* packet) {
    if (!packet) {
        return RC_BAD_PACKET;
    }

    memset(packet, 0, sizeof(ntp_packet_t));
    SET_NTP_LI_VN_MODE(packet, NTP_LI_UNSYNC, NTP_VERSION, NTP_MODE_CLIENT);

    packet->stratum= 0;
    packet->poll= 6;
    packet->precision= -20;

    get_current_ntp_time(&packet->xmit_time);
    // After you implement this, uncomment the line below to debug:
    //debug_print_bit_fields(packet); PASSED
    
    return RC_OK;
}

/*
 * GROUP 4: PROTOCOL ANALYSIS FUNCTIONS
 * These functions parse NTP responses and perform time calculations.
 */

//STUDENT TODO
// Decode NTP reference_id field based on stratum level
int decode_reference_id(uint8_t stratum, uint32_t ref_id, char *buff, int buff_sz){
    int size_needed= 5;

    if (ref_id != 0 && stratum >= 2){ size_needed= 16; }
    if (buff_sz < size_needed){ return RC_BUFF_TOO_SMALL; }
    if (ref_id == 0){
        strcpy(buff, "NONE");
        
        return RC_OK;
    }

    uint32_t networkID= htonl(ref_id);

    if (stratum >= 2){ inet_ntop(AF_INET, &networkID, buff, buff_sz); }
    else {
        memset(buff, 0, 5);
        memcpy(buff, &networkID, 4);
    }

    return RC_OK;
}

//STUDENT TODO
// Calculate NTP time offset and delay using standard algorithm
int calculate_ntp_offset(const ntp_packet_t* request, 
                        const ntp_packet_t* response,
                        const ntp_timestamp_t* recv_time, 
                        ntp_result_t* result) {
    
    if (request == NULL || response == NULL || recv_time == NULL || result == NULL){
        return RC_BAD_PACKET;
    }

    double t1= ntp_time_to_double(&request->xmit_time);
    double t2= ntp_time_to_double(&response->recv_time);
    double t3= ntp_time_to_double(&response->xmit_time);
    double t4= ntp_time_to_double(recv_time);

    double delay= (t4 - t1) - (t3 - t2);
    double offset= ((t2 - t1) + (t3 - t4)) / 2.0;

    // reject negative delays / invalid timestamps
    if (t4 < t1 || t3 < t2 || delay < 0){ return RC_BAD_PACKET; }

    result->delay= delay;
    result->offset= offset;

    double server_dispersion= GET_NTP_Q1616_TS(response->root_dispersion);
    double server_delay= GET_NTP_Q1616_TS(response->root_delay);

    result->final_dispersion= server_dispersion + (server_delay / 2.0) + (delay / 2.0);
    result->server_time= response->xmit_time;
    result->client_time= *recv_time;
    
    return RC_OK;
}

/*
 * GROUP 5: DISPLAY FUNCTIONS
 * These functions format and display NTP information for the user.
 */

//STUDENT TODO
// Print detailed NTP packet information in human-readable format
void print_ntp_packet_info(const ntp_packet_t* packet, const char* label, int packet_type) {
    char ref_id_str[16];

    if (packet_type == IS_REQUEST) {
        printf("\n--- %s Packet (client to server) ---\n", label);
    } else if (packet_type == IS_RESPONSE) {
        printf("\n--- %s Packet (server to client) ---\n", label);
    } else {
        printf("\n--- %s Packet (unknown type) ---\n", label);
    }

    printf("Leap Indicator: %u\n", GET_NTP_LI(packet));
    printf("Version: %u\n", GET_NTP_VN(packet));
    printf("Mode: %u\n", GET_NTP_MODE(packet));
    printf("Stratum: %u\n", packet->stratum);
    printf("Poll: %u\n", packet->poll);
    printf("Precision: %d\n", packet->precision);

    if (decode_reference_id(packet->stratum, packet->reference_id, ref_id_str, sizeof(ref_id_str)) == RC_OK) {
        printf("Reference ID: [0x%08X] %s\n", packet->reference_id, ref_id_str);
    } else {
        printf("Reference ID: [0x%08X] (decoding failed)\n", packet->reference_id);
    }

    printf("Root Delay: %.6f seconds\n", GET_NTP_Q1616_TS(packet->root_delay));
    printf("Root Dispersion: %.6f seconds\n", GET_NTP_Q1616_TS(packet->root_dispersion));

    print_ntp_time(&packet->ref_time, "Reference Time", LOCAL_TIME);
    print_ntp_time(&packet->orig_time, "Original Time (T1)", LOCAL_TIME);
    print_ntp_time(&packet->recv_time, "Receive Time (T2)", LOCAL_TIME);

    // send t1 for request | send t3 for response
    if (packet_type == IS_REQUEST){
        print_ntp_time(&packet->xmit_time, "Transmit Time (T1)", LOCAL_TIME);
    } else {
        print_ntp_time(&packet->xmit_time, "Transmit Time (T3)", LOCAL_TIME);
    }

}

//STUDENT TODO
// Print NTP synchronization results with user-friendly analysis
void print_ntp_results(const ntp_result_t* result) {
    char server_time_str[TIME_BUFF_SIZE];
    char client_time_str[TIME_BUFF_SIZE];

    ntp_time_to_string(&result->server_time, server_time_str, sizeof(server_time_str), LOCAL_TIME);
    ntp_time_to_string(&result->client_time, client_time_str, sizeof(client_time_str), LOCAL_TIME);

    printf("Server Time: %s (local time)\n", server_time_str);
    printf("Local Time:  %s (local time)\n", client_time_str);
    printf("Round Trip Delay: %.6f seconds\n", result->delay);
    printf("Time Offset: %.6f seconds\n", result->offset);
    printf("Final Dispersion: %.6f seconds\n", result->final_dispersion);

    if (result->offset > 0) {
        printf("\nYour clock is running BEHIND by %.3fms\n", result->offset * 1000);
    } else if (result->offset < 0) {
        printf("\nYour clock is running AHEAD by %.3fms\n", -result->offset * 1000);
    } else {
        printf("\nNo clock offset was measured.\n");
    }

    printf("Your estimated time error will be +/- %.3fms\n", result->final_dispersion * 1000);
}
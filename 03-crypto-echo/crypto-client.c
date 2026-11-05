/**
 * =============================================================================
 * STUDENT ASSIGNMENT: CRYPTO-CLIENT.C
 * =============================================================================
 * 
 * ASSIGNMENT OBJECTIVE:
 * Implement a TCP client that communicates with a server using an encrypted
 * protocol. Your focus is on socket programming and network communication.
 * The cryptographic functions are provided for you in crypto-lib.
 * 
 * =============================================================================
 * WHAT YOU NEED TO IMPLEMENT:
 * =============================================================================
 * 
 * 1. SOCKET CONNECTION (start_client function):
 *    - Create a TCP socket using socket()
 *    - Configure the server address structure (struct sockaddr_in)
 *    - Connect to the server using connect()
 *    - Handle connection errors appropriately
 *    - Call your communication loop function
 *    - Close the socket when done
 * 
 * 2. CLIENT COMMUNICATION LOOP:
 *    - Create a function that handles the request/response cycle
 *    - Allocate buffers for sending and receiving data
 *    - Maintain a session key (crypto_key_t) for encryption
 *    - Loop to:
 *      a) Get user command using get_command() (provided below)
 *      b) Build a PDU (Protocol Data Unit) from the command
 *      c) Send the PDU to the server using send()
 *      d) Receive the server's response using recv()
 *      e) Process the response (extract key, decrypt data, etc.)
 *      f) Handle exit commands and connection closures
 *    - Free allocated buffers before returning
 * 
 * 3. PDU CONSTRUCTION:
 *    - Consider creating a helper function to build PDUs
 *    - Fill in the PDU header (msg_type, direction, payload_len)
 *    - For MSG_DATA: copy plaintext to payload
 *    - For MSG_ENCRYPTED_DATA: use encrypt_string() to encrypt before copying
 *    - For MSG_KEY_EXCHANGE: no payload needed
 *    - For command messages: no payload needed
 *    - Return the total PDU size (header + payload)
 * 
 * =============================================================================
 * ONE APPROACH TO SOLVE THIS PROBLEM:
 * =============================================================================
 * 
 * FUNCTION STRUCTURE:
 * 
 * =============================================================================
 * IMPORTANT PROTOCOL DETAILS:
 * =============================================================================
 * 
 * PDU STRUCTURE:
 *   typedef struct crypto_pdu {
 *       uint8_t  msg_type;      // MSG_DATA, MSG_ENCRYPTED_DATA, etc.
 *       uint8_t  direction;     // DIR_REQUEST or DIR_RESPONSE
 *       uint16_t payload_len;   // Length of payload in bytes
 *   } crypto_pdu_t;
 * 
 *   typedef struct crypto_msg {
 *       crypto_pdu_t header;
 *       uint8_t      payload[]; // Flexible array
 *   } crypto_msg_t;
 * 
 * MESSAGE TYPES (from protocol.h):
 *   MSG_KEY_EXCHANGE     - Request/send encryption key
 *   MSG_DATA             - Plain text message
 *   MSG_ENCRYPTED_DATA   - Encrypted message (requires session key)
 *   MSG_CMD_CLIENT_STOP  - Client exit command
 *   MSG_CMD_SERVER_STOP  - Server shutdown command
 * 
 * TYPICAL MESSAGE FLOW:
 *   1. Client sends MSG_KEY_EXCHANGE request
 *   2. Server responds with MSG_KEY_EXCHANGE + key in payload
 *   3. Client extracts key: memcpy(&session_key, response->payload, sizeof(crypto_key_t))
 *   4. Client can now send MSG_ENCRYPTED_DATA
 *   5. Server responds with MSG_ENCRYPTED_DATA
 *   6. Client decrypts using decrypt_string()
 * 
 * =============================================================================
 * CRYPTO LIBRARY FUNCTIONS YOU'LL USE:
 * =============================================================================
 * 
 * int encrypt_string(crypto_key_t key, uint8_t *out, uint8_t *in, size_t len)
 *   - Encrypts a string before sending
 *   - Returns number of encrypted bytes or negative on error
 * 
 * int decrypt_string(crypto_key_t key, uint8_t *out, uint8_t *in, size_t len)
 *   - Decrypts received data
 *   - Returns number of decrypted chars or negative on error
 *   - NOTE: Output is NOT null-terminated, you must add '\0'
 * 
 * void print_msg_info(crypto_msg_t *msg, crypto_key_t key, int mode)
 *   - Prints PDU details for debugging
 *   - Use CLIENT_MODE for the mode parameter
 *   - VERY helpful for debugging your protocol!
 * 
 * =============================================================================
 * DEBUGGING TIPS:
 * =============================================================================
 * 
 * 1. Use print_msg_info() before sending and after receiving
 * 2. Check return values from ALL socket operations
 * 3. Verify payload_len matches actual data length
 * 4. Remember: recv() may return less bytes than expected
 * 5. Encrypted data requires a valid session key (check for NULL_CRYPTO_KEY)
 * 6. Use printf() liberally to trace program flow
 * 
 * =============================================================================
 * TESTING RECOMMENDATIONS:
 * =============================================================================
 * 
 * 1. Start simple: Get plain MSG_DATA working first
 * 2. Test key exchange: Send '#' command
 * 3. Test encryption: Send '!message' after key exchange
 * 4. Test exit commands: '-' for client exit, '=' for server shutdown
 * 5. Test error cases: What if server closes unexpectedly?
 * 
 * Good luck! Remember: Focus on the socket operations. The crypto is done!
 * =============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <stdint.h>
#include "crypto-client.h"
#include "crypto-lib.h"
#include "protocol.h"
#include "crypto-echo.h"

int client_loop(int socket_fd) {
    crypto_msg_t *request= malloc(BUFFER_SIZE);
    crypto_msg_t *response= malloc(BUFFER_SIZE);
    char input[BUFFER_SIZE];
    msg_cmd_t cmd;
    crypto_key_t session_key= NULL_CRYPTO_KEY;

    if (request == NULL || response == NULL){
        fprintf(stderr, "Memory allocation failed\n");
        free(request);
        free(response);
        return -1;
    }

    while (1){
        int status= get_command(input, sizeof(input), &cmd);

        if (status == CMD_NO_EXEC) {
            if (feof(stdin) || ferror(stdin)) break;
            continue;
        }

        int req_size= build_packet(&cmd, request, session_key);
        if (req_size < 0) continue;

        request->header.payload_len= htons(request->header.payload_len);

        if (send_all(socket_fd, (char*)request, req_size) < 0) break;

        ssize_t received= recv_all(socket_fd, (char*)response, sizeof(crypto_pdu_t));

        if (received <= 0) break;

        response->header.payload_len= ntohs(response->header.payload_len);

        if (response->header.direction != DIR_RESPONSE
                || response->header.msg_type != cmd.cmd_id
                || response->header.payload_len > MAX_MSG_DATA_SIZE){
            fprintf(stderr, "Invalid response header\n");
            break;
        }

        if (response->header.payload_len > 0){
            received= recv_all(socket_fd, (char*)response->payload, response->header.payload_len);
            if (received <= 0) break;
        }

        if (response->header.msg_type == MSG_KEY_EXCHANGE){
            if (response->header.payload_len != sizeof(crypto_key_t)){
                fprintf(stderr, "Invalid key exchange response\n");
                break;
            }

            crypto_key_t net_key;
            memcpy(&net_key, response->payload, sizeof(crypto_key_t));
            session_key= ntohs(net_key);

            printf("Received session key: 0x%04X\n", session_key);
        } else if (response->header.msg_type == MSG_ENCRYPTED_DATA){
            if (session_key == NULL_CRYPTO_KEY){
                fprintf(stderr, "No session key established\n");
                break;
            }

            uint8_t plaintext[BUFFER_SIZE];
            size_t msg_len= response->header.payload_len;

            if (msg_len > 0){
                int dec_len= decrypt_string(session_key, plaintext, response->payload, msg_len);

                if (dec_len < 0){
                    fprintf(stderr, "Decryption failed\n");
                    break;
                }
            }



            plaintext[msg_len]= '\0';
            printf("%s\n", (char*)plaintext);
        } else {
            printf("%.*s\n", (int)response->header.payload_len, (char*)response->payload);
        }
    }

    free(request);
    free(response);

    return 0;
}

int build_packet(const msg_cmd_t *cmd, crypto_msg_t *pdu, crypto_key_t key) {
    pdu->header.msg_type= cmd->cmd_id;
    pdu->header.direction= DIR_REQUEST;
    pdu->header.payload_len= 0;

    if (cmd->cmd_id == MSG_DATA) {
        size_t msg_len= strlen(cmd->cmd_line);
        
        if (msg_len > MAX_MSG_DATA_SIZE - 5) {
            fprintf(stderr, "Message too long\n");
            return -1;
        }

        memcpy(pdu->payload, cmd->cmd_line, msg_len);
        pdu->header.payload_len= msg_len;
    } else if (cmd->cmd_id == MSG_ENCRYPTED_DATA){
        if (key == NULL_CRYPTO_KEY){
            fprintf(stderr, "No session key available. Perform key exchange first.\n");
            return -1;
        }

        size_t msg_len= strlen(cmd->cmd_line);

        if(msg_len > MAX_MSG_DATA_SIZE - 5){
            fprintf(stderr, "Message too long\n");
            return -1;
        }

        if (msg_len > 0){
            int enc_len= encrypt_string(key, pdu->payload, (uint8_t*)cmd->cmd_line, msg_len);
            if (enc_len < 0){
                fprintf(stderr, "Encryption failed\n");
                return -1;
            }
            pdu->header.payload_len= enc_len;
        }
    } else if (cmd->cmd_id == MSG_KEY_EXCHANGE){
        pdu->header.payload_len= 0;
    } else {
        fprintf(stderr, "Unsupported command\n");
        return -1;
    }

    return sizeof(crypto_pdu_t) + pdu->header.payload_len;
}



/* =============================================================================
 * STUDENT TODO: IMPLEMENT THIS FUNCTION
 * =============================================================================
 * This is the main client function. You need to:
 * 1. Create a TCP socket
 * 2. Connect to the server
 * 3. Call your communication loop
 * 4. Clean up and close the socket
 * 
 * Parameters:
 *   addr - Server IP address (e.g., "127.0.0.1")
 *   port - Server port number (e.g., 1234)
 */
void start_client(const char* addr, int port) {
    int client_socket= socket(AF_INET, SOCK_STREAM, 0);

    if (client_socket < 0) {
        perror("socket");
        return;
    }

    struct sockaddr_in server_addr= {0};
    server_addr.sin_family= AF_INET;
    server_addr.sin_port= htons(port);

    if (inet_pton(AF_INET, addr, &server_addr.sin_addr) <= 0){
        fprintf(stderr, "Invalid address: %s\n", addr);
        close(client_socket);
        return;
    }

    if (connect(client_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0){
        perror("connect");
        close(client_socket);
        return;
    }

    printf("Connected to server %s:%d\n", addr, port);
    client_loop(client_socket);
    close(client_socket);

    return;
}


/* =============================================================================
 * PROVIDED HELPER FUNCTION: get_command()
 * =============================================================================
 * This function is FULLY IMPLEMENTED for you. It handles user input and
 * interprets special command characters.
 * 
 * HOW TO USE:
 *   char input_buffer[MAX_MSG_DATA_SIZE];
 *   msg_cmd_t command;
 *   int result = get_command(input_buffer, MAX_MSG_DATA_SIZE, &command);
 *   if (result == CMD_EXECUTE) {
 *       // command.cmd_id contains the message type
 *       // command.cmd_line contains the message text (or NULL)
 *   } else {
 *       // CMD_NO_EXEC means skip this command (like '?' for help)
 *   }
 * 
 * COMMAND FORMAT:
 *   Regular text      -> MSG_DATA (plain text message)
 *   !<message>        -> MSG_ENCRYPTED_DATA (encrypt the message)
 *   #                 -> MSG_KEY_EXCHANGE (request encryption key)
 *   -                 -> MSG_CMD_CLIENT_STOP (exit client)
 *   =                 -> MSG_CMD_SERVER_STOP (shutdown server)
 *   ?                 -> Show help (returns CMD_NO_EXEC)
 * 
 * RETURN VALUES:
 *   CMD_EXECUTE  - Command should be sent to server (use cmd_id and cmd_line)
 *   CMD_NO_EXEC  - Command was handled locally (like help), don't send
 * 
 * IMPORTANT NOTES:
 *   - The returned cmd_line is a pointer into cmd_buff (no need to free)
 *   - For commands without data (like '#'), cmd_line will be NULL
 *   - For '!' commands, cmd_line points to text AFTER the '!' character
 */
int get_command(char *cmd_buff, size_t cmd_buff_sz, msg_cmd_t *msg_cmd)
{
    if ((cmd_buff == NULL) || (cmd_buff_sz == 0)) return CMD_NO_EXEC;

    printf("> ");
    fflush(stdout);
    
    // Get input from user
    if (fgets(cmd_buff, cmd_buff_sz, stdin) == NULL) {
        printf("[WARNING] Error reading input command.\n\n");
        return CMD_NO_EXEC;
    }
    
    // Remove trailing newline
    cmd_buff[strcspn(cmd_buff, "\n")] = '\0';

    // Interpret the command based on first character
    switch (cmd_buff[0]) {
        case '!':
            // Encrypted message - everything after '!' is the message
            msg_cmd->cmd_id = MSG_ENCRYPTED_DATA;
            msg_cmd->cmd_line = cmd_buff + 1; // Skip the '!' character
            return CMD_EXECUTE;
            
        case '#':
            // Key exchange request - no message data
            msg_cmd->cmd_id = MSG_KEY_EXCHANGE;
            msg_cmd->cmd_line = NULL;
            return CMD_EXECUTE;
            
        case '$':
            // Digital signature (not implemented in this assignment)
            msg_cmd->cmd_id = MSG_DIG_SIGNATURE;
            msg_cmd->cmd_line = NULL;
            printf("[INFO] Digital signature command not implemented yet.\n\n");
            return CMD_NO_EXEC;
            
        case '-':
            // Client exit command
            msg_cmd->cmd_id = MSG_CMD_CLIENT_STOP;
            msg_cmd->cmd_line = NULL;
            return CMD_EXECUTE;
            
        case '=':
            // Server shutdown command
            msg_cmd->cmd_id = MSG_CMD_SERVER_STOP;
            msg_cmd->cmd_line = NULL;
            return CMD_EXECUTE;
            
        case '?':
            // Help - display available commands
            msg_cmd->cmd_id = MSG_HELP_CMD;
            msg_cmd->cmd_line = NULL;
            printf("Available commands:\n");
            printf("  <message>  : Send plain text message\n");
            printf("  !<message> : Send encrypted message (requires key exchange first)\n");
            printf("  #          : Request key exchange from server\n");
            printf("  ?          : Show this help message\n");
            printf("  -          : Exit the client\n");
            printf("  =          : Exit the client and request server shutdown\n\n");
            return CMD_NO_EXEC;
            
        default:
            // Regular text message
            msg_cmd->cmd_id = MSG_DATA;
            msg_cmd->cmd_line = cmd_buff;
            return CMD_EXECUTE;
    }
    
    return CMD_NO_EXEC;
}

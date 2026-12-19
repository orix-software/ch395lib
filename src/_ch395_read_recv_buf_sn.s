.include "ch395.inc"
.include "telestrat.inc"

.import popax

.export _ch395_read_recv_buf_sn
.import ch395_read_recv_buf_sn

.proc _ch395_read_recv_buf_sn
    ;;@proto void ch395_read_recv_buf_sn(unsigned char *buffer, unsigned int length, unsigned char ID_SOCKET);
    ;;@brief Read length bytes from the receive buffer of the socket into buffer (see ch395_read_recv_buf_sn)
    ;;@inputPARAM_buffer Ptr to fill
    ;;@inputPARAM_length Number of bytes to read (0 : nothing is read)
    ;;@inputPARAM_ID_SOCKET The socketid
    ;;@modifyMEM_RES
    ;;@modifyMEM_RESB

    ; fastcall : A = ID_SOCKET, length then buffer on the C stack
    pha                 ; Save socket id

    jsr     popax       ; Length
    sta     RESB
    stx     RESB + 1

    jsr     popax       ; Buffer
    sta     RES
    stx     RES + 1

    ldy     RESB        ; Y = low length
    ldx     RESB + 1    ; X = high length
    pla                 ; A = socket id
    jmp     ch395_read_recv_buf_sn
.endproc

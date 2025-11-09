#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <errno.h>

#include "worker.h"
#include "url_list.h"

volatile sig_atomic_t cont;

void stop(int n) {
    cont = 0;
}

int main(int argc, char* argv[]) {

    /* block all irrelevant signals */
    sigset_t blocked;
    sigfillset(&blocked);
    sigdelset(&blocked, SIGINT);
    sigdelset(&blocked, SIGQUIT);
    sigdelset(&blocked, SIGTERM);
    sigdelset(&blocked, SIGABRT);
    sigdelset(&blocked, SIGHUP);
    sigdelset(&blocked, SIGCONT);
    sigprocmask(SIG_SETMASK, &blocked, NULL);
    
    /* set action for terminating signals */
    struct sigaction term_action;
    term_action.sa_handler = stop;
    sigfillset(&term_action.sa_mask);
    term_action.sa_flags = 0;
    sigaction(SIGINT, &term_action, NULL);
    sigaction(SIGQUIT, &term_action, NULL);
    sigaction(SIGTERM, &term_action, NULL);
    sigaction(SIGABRT, &term_action, NULL);
    sigaction(SIGHUP, &term_action, NULL);

    cont = 1;
    int error = W_SUCCESS;
    /* open named pipe */
    int fifo = open(argv[1], O_RDONLY|O_NONBLOCK);
    if (fifo == -1) {   /* if failed, worker will terminate instead of raising SIGSTOP and manager will know of the failure */
        cont = 0;
        perror("worker failed to open fifo");
        error = EW_FIFOOPEN;
    }
    /* pipe was opened with non-blocking mode, we want to reset that */
    int flags = fcntl(fifo, F_GETFL);   /* get current flags */
    if (flags == -1) {
        cont = 0;
        error = EW_FCNTL;
    }
    else {
        flags = fcntl(fifo, F_SETFL, flags & ~O_NONBLOCK);  /* turn off flag O_NONBLOCK */
        if (flags == -1) {
            cont = 0;
            error = EW_FCNTL;
        }
    }

    while (cont) {
                
        /* worker always stops before reading, becoming available to be used */
        raise(SIGSTOP);

        int len = 0;
        ioctl(fifo, FIONREAD, &len); /* whenever worker receives SIGCONT, manager must have written in the pipe, therefore we know how many bytes to expect */
        char* filename = malloc((len+1)*sizeof(char));
        int b_read = 0, to_read = len, r;
        while(error == W_SUCCESS && b_read < to_read) { /* try to read */
            do {
                r = read(fifo, filename + b_read, to_read - b_read);
            } while (r == -1 && errno == EINTR);
            if (r == -1) {
                cont = 0;
                perror("worker failed to read");
                error = EW_FIFOREAD;
            }
            b_read += r;
        }
        /* worker will try to scan the file only if there was no error, there was a filename read and it is valid */
        /* in order for the filename to be valid its last byte must be '\0' */
        if (error == W_SUCCESS && to_read > 0 && filename[to_read-1] == '\0') error = scan_links(filename, argv[2]);
        free(filename);

    }

    /* at the end close the pipe; everything else is free'd/closed */
    close(fifo);
    exit(error);

}

/* scans filename for url sites and writes the results in output_path/filename.out */
int scan_links(char* full_path, char* output_path) {

    /* open file to be scanned */
    int input = open(full_path, O_RDONLY);
    /* find the filename without the full path by iterating from the end until before the first '/' or the beginning of the full path */
    char* filename = full_path + strlen(full_path);
    while (*(filename-1) != '/' && filename > full_path) {
        filename--;
    }
    
    /* with the filename found above create string "<filename>.out" */
    char* full_output_path = malloc((strlen(filename) + strlen(output_path) + 5)*sizeof(char));
    if (full_output_path == NULL) return EW_PATHMALLOC;
    strcpy(full_output_path, output_path);
    strcat(full_output_path, filename);
    strcat(full_output_path, ".out");
    /* create <filename>.out */
    int output = creat(full_output_path, 0644);
    free(full_output_path);
    if (output == -1) return EW_CREATOUT;

    char curr;  /* current character read */
    char buffer[WORKER_BUFF_SIZE];  /* buffer for reading */
    int i = 0;  /* buffer index */
    int state = EXPECTING_H;    /* state variable to keep track of url reading */
    int url_len = WORKER_URL_SIZE;  /* current memory allocated for keepin url sites */
    char* url = malloc(WORKER_URL_SIZE * sizeof(char)); /* current url site */
    if (url == NULL) return EW_SITEMALLOC; 
    char* old = NULL;
    int j = 0;  /* url buffer index */
    URLList* list = make_urllist(); /* url site list */
    if (list == NULL) {
        free(url);
        return EW_SITELIST;
    }
    int read_amount;    /* amount read from read() */
    int error = W_SUCCESS;  /* keeping track of errors, default success value */
    
    /* initial read */
    do {
        read_amount = read(input, buffer, WORKER_BUFF_SIZE);
    } while (read_amount == -1 && errno == EINTR);
    if (read_amount == -1) {
        perror("worker failed to read from file");
        free(url);
        destroy_urllist(list);
        close(input); close(output);
        return EW_SCAN_READ;
    }
    /* loop while there are still contents in the file; if it is empty this loop is ignored */
    while (read_amount > 0) {

        curr = buffer[i++]; /* current character */

        /* switch with cases where the state progress as more characters from "http://" are read */
        /* once final stated are reached, we begin to keep track of characters as we have detected a url */
        switch (state) 
        {
        case EXPECTING_H:
            if (curr == 'h') state = EXPECTING_T1;
            break;
        case EXPECTING_T1:
            if (curr == 't') state = EXPECTING_T2;
            else state = EXPECTING_H;
            break;
        case EXPECTING_T2:
            if (curr == 't') state = EXPECTING_P;
            else state = EXPECTING_H;
            break;
        case EXPECTING_P:
            if (curr == 'p') state = EXPECTING_COL;
            else state = EXPECTING_H;
            break;
        case EXPECTING_COL:
            if (curr == ':') state = EXPECTING_SL1;
            else state = EXPECTING_H;
            break;
        case EXPECTING_SL1:
            if (curr == '/') state = EXPECTING_SL2;
            else state = EXPECTING_H;
            break;
        case EXPECTING_SL2:
            if (curr == '/') state = EXPECTING_LET;
            else state = EXPECTING_H;
            break;
        case EXPECTING_LET: /* state after the final '/' in "http://" or a '.', where we expect a letter to be read */
            if (islower(curr) || isdigit(curr)) {   /* if it is a valid character */
                /* if we reached the end of the url buffer, expand it */
                if (j == url_len) {                    
                    url_len += WORKER_URL_SIZE;
                    old = url;
                    url = realloc(old, url_len*sizeof(char));
                    if (url == NULL) {
                        perror("realloc for url site failed");
                        free(old);
                        destroy_urllist(list);
                        close(input); close(output);
                        return EW_SITEREALLOC;
                    }
                }
                url[j++] = curr;    /* save current character as it is in the part of the url we are interested in */
                state = EXPECTING_END;  /* move to next state, where we can detect the end of the url site when it comes */
            }
            else state = EXPECTING_H;   /* otherwise, start over again until "http://" is detected again */
            break;
        case EXPECTING_END: /* state where we record any alphanumerical symbol as part of the url and stop recording when a whitespace or '/' is reached */

            if (isspace(curr) || curr == '/') { /* end of url site */
                /* if we reached the end of url expand it by one */
                if (j == url_len) { 
                    url_len++;
                    old = url;
                    url = realloc(old, url_len*sizeof(char));
                    if (url == NULL) {
                        perror("realloc for url failed");
                        free(old);
                        destroy_urllist(list);
                        close(input); close(output);
                        return EW_SITEREALLOC;
                    }
                }
                url[j] = '\0';  /* now it is a proper string */

                /* if the site starts with "www." pass the rest of it to the list, otherwise pass all of it */                
                if (strlen(url) > 4 && url[0] == 'w' && url[1] == 'w' && url[2] == 'w' && url[3] == '.') error =  insert_url_list(list, url+4);
                else error = insert_url_list(list, url);
                if (error == URL_FAIL) {
                    free(url);
                    destroy_urllist(list);
                    close(input); close(output);
                    return EW_SITESAVE;
                }

                j = 0;  /* reset url index */

                state = EXPECTING_H;    /* start looking for next url */
                break;
            }
            /* otherwise we write down current character as well */
            /* expand url buffer if needed */
            if (j == url_len) {
                url_len += WORKER_URL_SIZE;
                old = url;
                url = realloc(old, url_len*sizeof(char));
                if (url == NULL) {
                    perror("realloc for url site failed");
                    free(old);
                    destroy_urllist(list);
                    close(input); close(output);
                    return EW_SITEREALLOC;
                }
            }
            url[j++] = curr;
            if (curr == '.') state = EXPECTING_LET; /* if we read a '.' then we expect only a letter or number afterwards */
            /* otherwise the state doesn't change and we expect another character to add to the site or the site's end */

            break;
        
        default:
            break;
        }

        /* when we process all of the buffer, read again */
        if (i == read_amount) {
            do {
                read_amount = read(input, buffer, WORKER_BUFF_SIZE);
            } while (read_amount == -1 && errno == EINTR);
            if (read_amount == -1) {
                perror("failed to read");
                free(url);
                destroy_urllist(list);
                close(input); close(output);
                return EW_SITEMALLOC;
            }
            i = 0;
        }
        


    }

    /* if we were writing down a site when we reached the end of the file we must append it with '\0' and save it */
    if (error == W_SUCCESS && j > 0) {
        if (j == url_len) { 
            url_len++;
            old = url;
            url = realloc(url, url_len*sizeof(char));
            if (url == NULL) {
                perror("realloc for url failed");
                free(old);
                destroy_urllist(list);
                close(input); close(output);
                return EW_SITEREALLOC;
            }
        }
        url[j] = '\0';
        
        if (strlen(url) > 4 && url[0] == 'w' && url[1] == 'w' && url[2] == 'w' && url[3] == '.') error =  insert_url_list(list, url+4);
        else error = insert_url_list(list, url);
        
        if (error == URL_FAIL) {
            free(url);
            destroy_urllist(list);
            close(input); close(output);
            return EW_SITEREALLOC;
        }
    }
    free(url);

    /* write results in file */    
    if (urllist_write(output, list) == URL_FAIL) error = EW_SITEWRITE;
    
    /* delete list and close open files */
    destroy_urllist(list);
    close(input); close(output);

    return error;
}
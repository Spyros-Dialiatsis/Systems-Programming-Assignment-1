#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <signal.h>
#include <limits.h>
#include <sys/wait.h>
#include <dirent.h>
#include <errno.h>

#include "manager.h"
#include "worker_queue.h"
#include "util.h"

/* returns the minimum non-null pointer or null if both are null */
char* min_ptr(char* p1, char* p2) {
    if (p1 == NULL && p2 == NULL) return NULL;
    else if (p1 == NULL && p2 != NULL) return p2;
    else if (p1 != NULL && p2 == NULL) return p1;
    else return (p1 < p2) ? p1 : p2;
}

volatile sig_atomic_t cont;         /* 1 as long as we can continue with the program, 0 when it needs to wrap up and exit */
volatile sig_atomic_t workers_done; /* 1 when there are workers who are paused */

/* handler for terminating signals; just lets us know we are to finish the program */
void stop(int n) {
    cont = 0;           
}

/* handler for SIGCHLD; just lets us know that there are children that are stopped or have exited */
void worker_done(int n) {
    workers_done = 1;
}


int main(int argc, char* argv[]) {

    /* all irrelevant signals blocked */
    sigset_t blocked;
    sigfillset(&blocked);
    sigdelset(&blocked, SIGINT);
    sigdelset(&blocked, SIGQUIT);
    sigdelset(&blocked, SIGTERM);
    sigdelset(&blocked, SIGABRT);
    sigdelset(&blocked, SIGHUP);
    sigdelset(&blocked, SIGCHLD);
    sigprocmask(SIG_SETMASK, &blocked, NULL);
    
    struct sigaction term_action;
    term_action.sa_handler = stop;
    sigfillset(&term_action.sa_mask);
    term_action.sa_flags = 0;
    sigaction(SIGINT, &term_action, NULL);
    sigaction(SIGQUIT, &term_action, NULL);
    sigaction(SIGTERM, &term_action, NULL);
    sigaction(SIGABRT, &term_action, NULL);
    sigaction(SIGHUP, &term_action, NULL);

    struct sigaction chld_action;
    chld_action.sa_handler = worker_done;
    sigfillset(&chld_action.sa_mask);
    chld_action.sa_flags = 0;
    sigaction(SIGCHLD, &chld_action, NULL);

    cont = 1;   /* normally we are to continue */

    char* path;
    if (argc == 1) path = ".";
    else if (argc == 3 && strcmp(argv[1], "-p") == 0) path = argv[2];
    else {
        perror("incorrect argument amount");
        printf("Usage: ./sniffer [-p path]\n");
        exit(EM_USE);
    }

    if (strlen(path) == 0) {
        perror("empty path given");
        exit(EM_USE);
    }

    DIR* path_dir;
    if ((path_dir = opendir(path)) == NULL) {
        perror("failed to access directory given");
        exit(EM_NODIR);
    }
    if (closedir(path_dir) == -1) {
        perror("directory given was opened but not properly closed; continuing");
    }

    /* create process-specific directory in /temp/ for the workers' named pipes */
    /* directory name is FIFO_DIR concatenated with the process id */
    char* manager_id = num_to_str(getpid());
    if (manager_id == NULL) return EM_FIFODIRNAME;
    char* fifo_dir = malloc((strlen(FIFO_DIR) + strlen(manager_id) + 2)*sizeof(char));
    strcpy(fifo_dir, FIFO_DIR);
    strcat(fifo_dir, manager_id);
    strcat(fifo_dir, "/");
    if (mkdir(fifo_dir, FIFO_DIR_PERMS) == -1) {
        perror("failed to create worker fifo directory");
        exit(EM_FIFODIR);
    }
    free(manager_id);

    /* try to create directory for results. if it already exists it must be accessible */
    DIR* out_dir;
    if (mkdir(OUT_DIR,0744) == -1 && ((out_dir = opendir(OUT_DIR)) == NULL && errno == ENOENT)) {
        perror("failed to create/access output directory");
        rmdir(fifo_dir);
        exit(EM_OUTDIR);
    }
    if (out_dir != NULL && closedir(out_dir) == -1) {
        rmdir(fifo_dir);
        exit(EM_OUTDIR_CL);
    }

    /* unnamed pipe for manager-listener communication */
    int listener_pipe[2];
    if (pipe(listener_pipe) == -1) {
        perror("failed to create listener pipe");
        rmdir(fifo_dir);
        exit(EM_LISTENPIPE);
    }

    /* creating listener process */
    pid_t listen_id;
    if ((listen_id = fork()) == 0) {
        if (listen_id == -1) exit(EM_LISTENFORK);

        /* removing all signals from mask, inotifywait may add any on its own if necessary */
        sigemptyset(&blocked);
        sigprocmask(SIG_SETMASK, &blocked, NULL);

        sigfillset(&term_action.sa_mask);
        term_action.sa_handler = SIG_DFL;
        sigaction(SIGINT, &term_action, NULL);      /* default action for all signals whose handler was set as term_action/workers_done */
        sigaction(SIGQUIT, &term_action, NULL);
        sigaction(SIGTERM, &term_action, NULL);
        sigaction(SIGABRT, &term_action, NULL);
        sigaction(SIGHUP, &term_action, NULL);
        sigaction(SIGCHLD, &term_action, NULL);

        /* redirecting fd STDOUT_FILENO with dup2 to refer to write end of listen pipe */
        close(listener_pipe[0]);
        if (dup2(listener_pipe[1],STDOUT_FILENO) == -1) {
            perror("failed to redirect listener output");
            close(listener_pipe[0]); close(listener_pipe[1]);
            exit(EL_DUP2);
        }
        if (close(listener_pipe[1]) == -1) perror("listener failed to close original fd for listener_pipe[1]");    /* closing initial fd of write end of pipe */
        if (close(STDERR_FILENO) == -1) perror("listener failed to close STDERR_FILENO");       /* closing STDERR_FILENO for inotifywait in order to get only updates on the directory */
        /* inotifywait set up to send only "create" and "moved_to" updates that we care about */
        execlp("inotifywait", "inotifywait", "-m", "-e", "create", "-e", "moved_to", path, NULL);
        perror("failed to exec inotifywait");   /* just in case exec fails */
        raise(SIGINT);
        exit(EL_EXEC);
    }
    if (listen_id == -1) {
        perror("failed to fork listener");
        close(listener_pipe[0]); close(listener_pipe[1]);
        exit(EM_LISTENFORK);
    }
    if (close(listener_pipe[1])) perror("manager failed to close listener_pipe[1]");
    

    char curr = 0;                  /* current character read from listener pipe */
    char buff[MANAGER_BUFF_SIZE];   /* buffer for reading from listener pipe */
    int i = 0;                      /* buffer index */
    char* filename;                 /* filename from listener's message */
    char* old;                      
    char* listen_msg = NULL;        /* listener's message: gradually constructed from each character in the pipe */
    int listen_len = 0;             /* space so far allocated to the message */
    int j = 0;                      /* message index */
    int read_amount = 0;            /* amount read from read system call */
    char *p_create, *p_moved, *min_p;
    int error = M_SUCCESS;          /* indicates possible errors encountered */

    workers_done = 0;
    WorkerQueue* queue;             /* special structure holding all the informtion about the workers and arranging the available ones in a queue */
    queue = make_worker_queue(fifo_dir, FIFO_BASE_NAME, OUT_DIR);
    if (queue == NULL) {
        perror("failed to create worker queue");
        close(listener_pipe[0]);
        exit(EM_WORKQUEUE);
    }

    /* main manager loop: reading events and assigning files to workers */
    while (cont) {

        /* first: reading event */
        listen_msg = malloc(MANAGER_BUFF_SIZE*sizeof(char));
        listen_len = MANAGER_BUFF_SIZE;
        j = 0;
        do {

            /* last character saved was processed, refill buffer */
            if (cont && i == read_amount) {
                /* try to read; */
                do {
                    read_amount = read(listener_pipe[0], buff, cont * MANAGER_BUFF_SIZE);
                } while (cont && read_amount == -1 && errno == EINTR); /* if read was interrupted by a signal, try again */
                if(cont && read_amount == -1) {                                /* stop if something was read or an error occurs */
                    perror("failed to read from listener");
                    cont = 0; /* stop manager loop */
                    error = EM_READLISTEN;
                }
                i = 0; /* restart buffer character processing */
            }

            /* maximum message capacity reached, extend message buffer */
            if (cont && j == listen_len) {
                listen_len += MANAGER_BUFF_SIZE;
                old = listen_msg;
                if (cont && (listen_msg = realloc(old, listen_len*sizeof(char))) == NULL) {
                    perror("realloc for listen message failed");
                    cont = 0;
                    error = EM_MSGREALLOC;
                }
            }

            /* if no errors have occured we can write the current character in the messae buffer */
            if (cont) {
                curr = buff[i++];
                if (curr != '\n') listen_msg[j++] = curr;   /* new line denotes end of message for a single file */
            }

        } while (cont && curr != '\n');
        
        /* last character should be '\0' to denote end of a string */
        /* if we have reached the end of the message buffer, we extend it by one */
        if (cont && j == listen_len) {
            listen_len++;
            old = listen_msg;
            if (cont && (listen_msg = realloc(old, listen_len*sizeof(char))) == NULL) {
                perror("realloc for listen message failed");
                cont = 0;
                error = EM_MSGREALLOC;
            }
        }
        if (cont) listen_msg[j] = '\0';


        p_create = strstr(listen_msg, "CREATE");    /* first appearance of "CREATE" in listener message */
        p_moved = strstr(listen_msg, "MOVED_TO");   /* first appearance of "MOVED_TO" in listener message */

        min_p = min_ptr(p_create, p_moved);         /* because of listener arguments message should contain one of two strings */
        if (min_p == p_create) filename = p_create + 7;           /* in the first case filename comes 7 positions after it */                       
        else if (min_p == p_moved) filename = p_moved + 9;        /* in the second, 9 */
        else {
            write(STDERR_FILENO, "error; invalid message from listener\n", 38);
            cont = 0;
            error = EM_INVALIDLISTEN;               /* otherwise, the message is invalid */
        }

        /* file assignment section */
        /* this section is considered critical and all signals are blocked to be processed afterwards */
        sigset_t temp_blocked;
        sigfillset(&temp_blocked);
        sigprocmask(SIG_SETMASK, &temp_blocked, NULL);
        if (cont) {                                     /* continue only if we have no reason to terminate (no errors or SIGINT) */
            /* concatenate directory with filename to get full path */
            int path_len = strlen(path);
            char* full_name = malloc((path_len + strlen(filename) + 2) * sizeof(char));
            strcpy(full_name, path);
            strcat(full_name, "/");
            strcat(full_name, filename);

            /* if there are workers stopped again (or dead), workers_done is 1 from SIGCHLD handler */
            int status;
            pid_t done = 0;
            if (workers_done) {
                workers_done = 0;
                /* find all workers who have stopped and restore them in the queue */
                do {
                    done = waitpid(-1, &status, WNOHANG|WUNTRACED);     /* gives stopped worker pids until it is 0 */
                    if (done == listen_id && (WIFEXITED(status) || WIFSIGNALED(status))) cont = 0;  /* if we detected listener death terminate after assignment */
                    else if (done != 0) {
                        if (WIFSTOPPED(status)) {   /* if worker is stopped */
                            if (WSTOPSIG(status) == SIGSTOP) update_queue(queue, done); /* and stopped by SIGSTOP, it is added to the queue */
                            else remove_worker(queue, done, QUEUE_SUCC);    /* otherwise, it isn't dead, but is discarded */
                        } 
                        else remove_worker(queue, done, QUEUE_FAIL);    /* if worker has exited for any reason its node must be discarded */
                    }
                } while (done != 0); /* stop when no more workers are currently stopped/dead */
            }
            /* assign file to a worker */
            pid_t worker = assign_file(queue, full_name);

            /* if no assignment was possible, even with no available workers no new worker could be created, which is an error */
            if (worker == QUEUE_NO_WORKER) {
                write(STDERR_FILENO, "error; failed to assign file to worker\n", 40);
                cont = 0;
                error = EM_NOASSIGN;
            }
            
            free(full_name);
            full_name = NULL;
        }
        sigprocmask(SIG_SETMASK, &blocked, NULL);   /* unblock all signals */

        free(listen_msg);
        listen_msg = NULL;

    }

    /* exiting section */

    destroy_worker_queue(queue);    /* destroy worker queue and all workers it manages */
    kill(listen_id, SIGINT);        /* tell listener to stop */
    waitpid(listen_id, NULL, 0);
    if(close(listener_pipe[0]) == -1) perror("manager failed to close listener_pipe[0] before exiting");
    rmdir(fifo_dir);
    free(fifo_dir);
    exit(error);
    
}
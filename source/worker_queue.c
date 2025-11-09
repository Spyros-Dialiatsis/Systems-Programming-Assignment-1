#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <signal.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <sys/wait.h>

#include "worker_queue.h"
#include "manager.h"
#include "util.h"

/* struct holding information on a worker */
struct worker_node {

    pid_t worker;               /* pid of a worker process */
    int worker_fifo;            /* file descriptor of the named pipe used by the worker */
    char* worker_fifo_name;     /* named pipe's name */
    struct worker_node* next;   /* next node in the queue/busy list */

};

/* allocates memory to a worker node, creates the corresponding named pipe and worker and returns a pointer to a worker node */
WorkerNode* make_worker_node(char* fifo_name, char* output_dir, WorkerNode* next) {

    WorkerNode* node = malloc(sizeof(WorkerNode));
    if (node == NULL) return NULL;

    node->worker_fifo_name = malloc((strlen(fifo_name) + 1)*sizeof(char));
    if (node->worker_fifo_name == NULL) {
        free(node);
        return NULL;
    }
    /* create named pipe for worker */
    strcpy(node->worker_fifo_name, fifo_name);
    if (mkfifo(node->worker_fifo_name, FIFO_PERMS) == -1) {
        perror("failed to create named pipe for worker");
        free(node->worker_fifo_name);
        free(node);
        return NULL;
    }

    pid_t id;
    if ((id = fork()) == 0) {
        execlp(WORKER, WORKER, node->worker_fifo_name, output_dir, NULL);
        perror("failed to exec worker");
        exit(0);        
    }
    if (id == -1) {
        unlink(node->worker_fifo_name); /* if fork failed we must delete the pipe created */
        free(node->worker_fifo_name);
        free(node);
        return NULL;
    }
    node->worker = id;

    /* wait to see if worker succesfully opens pipe */
    int status;
    waitpid(node->worker, &status, WUNTRACED);
    if (WIFEXITED(status) || WIFSIGNALED(status)) { /* if worker failed to open pipe then delete pipe, free so far allocated memory and return NULL */
        unlink(node->worker_fifo_name);
        free(node->worker_fifo_name);
        free(node);
        return NULL;
    }
    node->worker_fifo = open(fifo_name, O_WRONLY);  /* else manager procedes to open the pipe as well */

    if (node->worker_fifo == -1) {  /* if manager failed to open pipe then signal worker to finish */
        /* send sigint and then sigcont and wait to see if worker paused again or terminated */
        /* try until child is terminated */
        do {
            kill(node->worker, SIGINT);                 
            kill(node->worker, SIGCONT);
            waitpid(node->worker, &status, WUNTRACED);
        } while (!(WIFEXITED(status) || WIFSIGNALED(status)));
        unlink(node->worker_fifo_name);
        free(node->worker_fifo_name);
        free(node);
        return NULL;
    }

    node->next = next;
    return node;

}

/* frees memory of a worker node, and terminates its worker and deletes its named pipe, returns pointer to the next node */
WorkerNode* destroy_worker_node(WorkerNode* node, int worker_on) {

    int status;
    if (worker_on == QUEUE_SUCC) { /* if worker is still going terminate it */
        /* send sigint and then sigcont and wait to see if worker paused again or terminated */
        /* try until child is terminated */
        do {
            kill(node->worker, SIGINT);
            kill(node->worker, SIGCONT);
            waitpid(node->worker, &status, WUNTRACED);
        } while (!(WIFEXITED(status) || WIFSIGNALED(status)));
    }
    
    
    close(node->worker_fifo);
    unlink(node->worker_fifo_name);
    free(node->worker_fifo_name);
    
    WorkerNode* next = node->next;
    free(node);
    return next;

}

/* struct containing a queue of available workers and extra data needed, through which workers can be managed */
struct worker_queue {

    WorkerNode* avail_head; /* head of available worker queue, new files are assigned to the worker of this node */
    WorkerNode* avail_end;  /* last node in the queue, nodes of available workers are inserted using this pointer at the end */

    WorkerNode* busy_head; /* list with the nodes of busy workers */

    int total;      /* total amount of workers */
    int available;  /* amount of available workers */
    int busy;       /* amount of busy workers */

    char* fifo_dir;     /* directory of named pipes */
    char* fifo_base;    /* prefix of all named pipes, to be followed by a unique number in order to create different named pipes each time */
    char* output_dir;   /* directory for .out files */

};

/* allocates memory and returns a pointer to a worker queue */
WorkerQueue* make_worker_queue(char* fifo_dir, char* fifo_base, char* output_dir) {

    WorkerQueue* queue = malloc(sizeof(WorkerQueue));
    if (queue == NULL) return NULL;
    
    queue->avail_head = NULL;
    queue->avail_end = NULL;
    
    queue->busy_head = NULL;

    queue->total = 0;
    queue->available = 0;
    queue->busy = 0;

    /* copy fifo and output directory names and fifo base name */
    int fifo_dir_len = strlen(fifo_dir), output_dir_len = strlen(output_dir);
    queue->fifo_dir = malloc((fifo_dir_len+1)*sizeof(char));
    if (queue->fifo_dir == NULL) {
        free(queue);
        return NULL;
    }
    strcpy(queue->fifo_dir, fifo_dir);
    queue->fifo_base = malloc((strlen(fifo_base)+1) * sizeof(char));
    if (fifo_base == NULL) {
        free(queue->fifo_dir);
        free(queue);
        return NULL;
    }
    strcpy(queue->fifo_base, fifo_base);
    queue->output_dir = malloc((output_dir_len+1)*sizeof(char));
    if (queue->output_dir == NULL) {
        free(queue->fifo_dir);
        free(queue->fifo_base);
        free(queue);
        return NULL;
    }
    strcpy(queue->output_dir, output_dir);

    return queue;

}

/* frees memory of a worker queue, terminates all running workers and deletes their named pipes */
void destroy_worker_queue(WorkerQueue* queue) {

    /* destroy every node */
    /* destroy_worker_node returns the next in the queue/list so these simple loops are enough */
    WorkerNode* node = queue->avail_head;
    while(node != NULL) node = destroy_worker_node(node, QUEUE_SUCC);
    node = queue->busy_head;
    while(node != NULL) node = destroy_worker_node(node, QUEUE_SUCC);

    free(queue->fifo_dir);
    free(queue->fifo_base);
    free(queue->output_dir);
    free(queue);
}

/* assigns a file to the worker on the head of the queue */
pid_t assign_file(WorkerQueue* queue, char* filename) {
    
    /* if the queue is empty we create a new node with a new worker */
    if (queue->avail_head == NULL) {
        /* each pipe has fifo_base followed by the current value of queue->total as its name */
        /* this way, all pipes are uniquely named */
        char* fifo_name = malloc((strlen(queue->fifo_dir) + strlen(queue->fifo_base) + num_to_str_len(queue->total)) * sizeof(char));
        if (fifo_name == NULL) {
            return QUEUE_NO_WORKER;
        }
        /* construct name */
        strcpy(fifo_name, queue->fifo_dir);
        strcat(fifo_name, queue->fifo_base);
        char* str_total = num_to_str(queue->total);
        if (str_total == NULL) {
            free(fifo_name);
            return QUEUE_NO_WORKER;
        }
        strcat(fifo_name, str_total);
        free(str_total);
        /* make worker node, creating new worker process and named pipe in the process */
        queue->avail_head = make_worker_node(fifo_name, queue->output_dir, NULL);
        free(fifo_name);
        if (queue->avail_head == NULL) {
            return QUEUE_NO_WORKER;
        }
        queue->total++;
        queue->available++;
    }
    
    /* in all cases from now on we should have a node with an available worker at the head */
    /* first write the filename */
    int written = 0, to_write = strlen(filename)+1, w;
    while (written < to_write) {
        do {
            w = write(queue->avail_head->worker_fifo, filename + written, to_write - written);
        } while (w == -1 && errno == EINTR);
        if (w == -1) {              /* if write fails worker named pipe will contain invalid string */
            WorkerNode* next = queue->avail_head->next;         
            destroy_worker_node(queue->avail_head, QUEUE_SUCC); /* terminate worker */
            queue->avail_head = next;   /* set the queue head and end accordingly */
            if (queue->avail_head == NULL) queue->avail_end = NULL;
            queue->total--;     
            queue->available--;
            return QUEUE_NO_WORKER;
        }
        written += w;
    }
    kill(queue->avail_head->worker, SIGCONT);   /* signal worker to continue */

    /* remove worker from queue and insert it in busy list */
    WorkerNode* next = queue->avail_head->next; 
    queue->avail_head->next = queue->busy_head; /* set next of worker as current first in the busy list */
    queue->busy_head = queue->avail_head;       /* set worker as new first in the busy list */
    queue->avail_head = next;                   /* set former next of worker as new ead in the queue */
    if (queue->avail_head == NULL) {    /* if the queue emptied, end is NULL too */
        queue->avail_end = NULL;
    }
    queue->available--;
    queue->busy++;

    return queue->busy_head->worker;

}

/* removes a worker from the queue completely */
void remove_worker(WorkerQueue* queue, pid_t worker, int worker_on) {
    /* first look in the busy list */
    WorkerNode* curr = queue->busy_head;
    WorkerNode* prev = NULL;
    while ((curr != NULL) && (curr->worker != worker)) { /* iterate until it is found */
        prev = curr;
        curr = curr->next;
    }
    if (curr != NULL) { /* if it exists */
        if (prev != NULL) { /* if a previous node exists, its prev->next is the worker's next  */
            prev->next = destroy_worker_node(curr, worker_on);
        }
        else queue->busy_head = destroy_worker_node(curr, worker_on);   /* else its next becomes the new list ead */
        
        queue->busy--;
        queue->total--;
        return;
    }

    /* else search in the available queue */
    curr = queue->avail_head;
    prev = NULL;
    while ((curr != NULL) && (curr->worker != worker)) {    /* find node and previous */
        prev = curr;
        curr = curr->next;
    }
    if (curr != NULL) {
        if (queue->avail_end == curr) queue->avail_end = prev; /* if the node was last, previous becomes new last; if previous is NULL, since the worker was last, the queue is empty */
        if (prev != NULL) { 
            prev->next = destroy_worker_node(curr, worker_on);
        }
        else queue->busy_head = destroy_worker_node(curr, worker_on);
        
        queue->available--;
        queue->total--;
    }
}

/* assigns worker as available again by placing it at the end of the available queue */
void update_queue(WorkerQueue* queue, pid_t worker) {

    WorkerNode* curr = queue->busy_head;
    WorkerNode* prev = NULL;
    /* search for the node and the previous node in the busy list */
    while ((curr != NULL) && (curr->worker != worker)) {
        prev = curr;
        curr = curr->next;
    }
    if (curr != NULL) { /* if it exists */
        if (prev != NULL) { /* if the previous one exists its next becomes the worker's next */
            prev->next = curr->next;
        }
        else {
            queue->busy_head = curr->next; /* else the new head  becomes the worker's next */
        }
        curr->next = NULL;  /* worker will be placed at the end of the queue, will have no next */
        
        if (queue->avail_head == NULL) {    /* if queue was empty both head and end point to the worker */
            queue->avail_head = curr;
            queue->avail_end = curr;
        }
        else {  /* otherwise, last node's next becomes the new worker, which is then set as the new last worker */
            queue->avail_end->next = curr;
            queue->avail_end = curr;
        }
        queue->busy--;
        queue->available++;
    }

}

/* returns the total amount of workers and sets the contents of available and busy as the number of available and busy workers
   respectively */
int worker_amount(WorkerQueue* queue, int* available, int* busy) {
    if (available != NULL) *available = queue->available;
    if (busy != NULL) *busy = queue->busy;
    return queue->total;
}
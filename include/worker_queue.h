#define WORKER "./bin/worker"   /* worker executable */

#define QUEUE_SUCC 0        /* denotes success */
#define QUEUE_FAIL 1        /* denotes failure */
#define QUEUE_NO_WORKER 0

/* struct holding information on a worker */
typedef struct worker_node WorkerNode;

/* struct containing a queue of available workers and extra data needed, through which workers can be managed */
typedef struct worker_queue WorkerQueue;

/* allocates memory and returns a pointer to a worker queue */
WorkerQueue* make_worker_queue(char* fifo_dir, char* fifo_base, char* output_dir);

/* frees memory of a worker queue, terminates all running workers and deletes their named pipes */
void destroy_worker_queue(WorkerQueue* queue);

/* assigns a file to the worker on the head of the queue */
pid_t assign_file(WorkerQueue* queue, char* filename);

/* assigns worker as available again by placing it at the end of the available queue */
void update_queue(WorkerQueue* queue, pid_t worker);

/* removes a worker from the queue completely */
void remove_worker(WorkerQueue* queue, pid_t worker, int worker_on);

/* returns the total amount of workers and sets the contents of available and busy as the number of available and busy workers
   respectively */
int worker_amount(WorkerQueue* queue, int* available, int* busy);

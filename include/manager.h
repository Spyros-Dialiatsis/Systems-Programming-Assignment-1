#define FIFO_DIR "/tmp/worker_fifos"    /* directory for the workers' named pipes */
#define OUT_DIR  "./worker_output/"     /* directory for the workers' output */
#define FIFO_BASE_NAME "f"              /* prefix common to all named pipe names */
#define FIFO_DIR_PERMS 0744             /* permissions */
#define FIFO_PERMS 0744

#define MANAGER_BUFF_SIZE 4160          /* size of the buffer used for reading */


/*    manager exit values    */

#define M_SUCCESS 0             /* manager exits successfully */

#define EM_FIFODIR 1            /* manager failed to create/access directory for worker's named pipes */
#define EM_FIFODIR_CL 2         /* manager failed to close said directory if opened */
#define EM_OUTDIR 3             /* manager failed to create/access directory for .out files */
#define EM_OUTDIR_CL 4          /* manager failed to close said directory if opened */
#define EM_LISTENPIPE 5         /* manager failed to create pipe to be used with listener */
#define EM_LISTENFORK 6         /* fork for listener failed */
#define EM_WORKQUEUE 9          /* manager failed to create worker queue */
#define EM_READLISTEN 10        /* manager failed to read from listener pipe */
#define EM_MSGREALLOC 11        /* manager failed to realloc memory for listener's message */
#define EM_FIFODIRNAME 12       /* manager failed to construct directory number for worker's named pipes */
#define EM_USE 13               /* program is called incorrectly: wrong number of arguments */
#define EM_EMPTYPATH 14         /* empty path passed as argument */
#define EM_INVALIDLISTEN 15     /* invalid message fron listener */
#define EM_NOASSIGN 16          /* failed to assign file to worker */
#define EM_NODIR 17             /* path given doesn't exist */

#define EL_DUP2 7               /* listener failed to redirect STDOUT_FILENO with dup2 */
#define EL_EXEC 8               /* exec for listener failed */
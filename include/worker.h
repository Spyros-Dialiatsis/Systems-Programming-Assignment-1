#define WORKER_BUFF_SIZE 4096   /* buffer for reading files */
#define WORKER_URL_SIZE 32      /* amount of memory by which the temporary buffer for url sites is increased each time necessary */

/* different "states" during reading: each state denotes the character that we must read next in order to begin/stop keeping
   track of a url site */
#define EXPECTING_H    0
#define EXPECTING_T1   1
#define EXPECTING_T2   2
#define EXPECTING_P    3
#define EXPECTING_COL  4
#define EXPECTING_SL1  5
#define EXPECTING_SL2  6
#define EXPECTING_LET  7
#define EXPECTING_END  8


/* exit values for worker */

#define W_SUCCESS 0                 /* worker succesfully exits */

#define EW_FIFOOPEN 1               /* worker failed to open fifo */
#define EW_FIFOREAD 2               /* worker failed to read from fifo */
#define EW_PATHMALLOC 3             /* worker failed to malloc memory for the output filename */
#define EW_CREATOUT 4               /* worker failed to create output file */
#define EW_SITEMALLOC 5             /* worker failed to malloc memory for site url */
#define EW_SITEREALLOC 6            /* worker failed to realloc memory for site url */
#define EW_SITELIST 7               /* worker failed to create url site list */ 
#define EW_SCAN_READ 8              /* worker failed to read from file */
#define EW_SITESAVE 9               /* worker failed to insert url site in list */
#define EW_SITEWRITE 10             /* worker failed to write sites in output file */
#define EW_FCNTL 11                 /* worker failed to use fnctl to reset named pipe as in not non-blocking mode */


/* scans filename for url sites and writes the results in output_path/filename.out */
int scan_links(char* filename, char* output_path);
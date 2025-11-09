#define URL_SUCC 0      /* denotes success */
#define URL_FAIL 1      /* denotes failure */

typedef struct url_list_node URLNode;       /* node holding info on a url site */
typedef struct url_list URLList;            /* list of such nodes in which site appearances are stored */

/* allocates memory for a list, creates it and returns a pointer to it */
URLList* make_urllist();

/* destroys a list and frees the memory it occupies */
void destroy_urllist(URLList* list);

/* inserts a url site appearance in a list */
int insert_url_list(URLList* list, const char* url);

/* writes the contents of a list in a file */
int urllist_write(int fd, URLList* list);
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>

#include "url_list.h"
#include "util.h"

/* node holding info on a url site */
struct url_list_node
{
    char* url;                  /* url site  */
    int appearances;            /* number of appearances in file */
    struct url_list_node* next; /* next node in list */
};

/* allocates memory for a list node, creates it and returns a pointer to it */
URLNode* make_urlnode(const char* url, int app, URLNode* next) {
    URLNode* node = malloc(sizeof(URLNode));
    if (node != NULL) {
        node->url = malloc((strlen(url)+1)*sizeof(char));   /* need memory for site */
        if (node->url == NULL) {                            
            free(node);
            return NULL;
        }
        strcpy(node->url,url);
        node->appearances = app;
        node->next = next;
    }
    return node;
}

/* destroys a list node and frees the memory it occupies */
URLNode* destroy_urlnode(URLNode* node) {
    free(node->url);
    URLNode* next = node->next;
    free(node);
    return next;
}

/* allocates memory for and returns pointer to the data of the url in the form of a string 
   "<site> <appearances>\n" to be written later */
char* urlnode_data(URLNode* node) {
    int url_len = strlen(node->url);
    int app_len = num_to_str_len(node->appearances);
    char* app = num_to_str(node->appearances);
    if (app == NULL) return NULL;

    char* dataline = malloc((url_len+app_len+3)*sizeof(char));
    if (dataline == NULL) {
        free(app);
        return NULL;
    }
    strcpy(dataline,node->url);
    strcat(dataline," ");
    strcat(dataline, app);
    strcat(dataline, "\n");
    free(app);
    return dataline;
}

/* writes contents of a node in file fd */
int urlnode_write(int fd, URLNode* node) {
    if (node == NULL) return URL_SUCC;
    char* dataline = urlnode_data(node);
    if (dataline == NULL) return URL_FAIL;
    if (node->next == NULL) dataline[strlen(dataline)-1] = '\0'; /* if this is the last site, no \n necessary */
    int written = 0, w;
    int to_write = strlen(dataline);
    while (written < to_write) {
        do {
            w = write(fd, dataline + written, to_write - written);
        } while (w == -1 && errno == EINTR);
        if (w == -1) return URL_FAIL;
        written += w;
    }
    free(dataline);
    return URL_SUCC;
}

/* list of such nodes in which site appearances are stored */
struct url_list
{
    URLNode* head;
};

/* allocates memory for a list, creates it and returns a pointer to it */
URLList* make_urllist() {
    URLList* list = malloc(sizeof(URLList));
    if (list != NULL) list->head = NULL;
    return list;
}

/* destroys a list and frees the memory it occupies */
void destroy_urllist(URLList* list) {
    URLNode* node = list->head;
    URLNode* next;
    while (node != NULL) {
        next = node->next;
        destroy_urlnode(node);
        node = next;
    }
    free(list);
}

/* inserts a url site appearance in a list */
int insert_url_list(URLList* list, const char* url) {
    /* if the list is empty just create first node */
    if (list->head == NULL) {
        if ((list->head = make_urlnode(url,1,NULL)) != NULL) return URL_SUCC;
        else return URL_FAIL;
    }
    else {
        /* otherwise try to find if site already in list */
        URLNode* node = list->head;
        URLNode* prev;
        while (node != NULL) {
            if (strcmp(node->url, url) == URL_SUCC) {   /* site already in list, increment number of appearances */
                node->appearances++;
                break;
            }
            prev = node;
            node = node->next;
        }
        if (node == NULL) {     /* site not in list, make new node */
            prev->next = make_urlnode(url, 1, NULL);    /* previous node exists because otherwise we would be in case list->head == NULL */
            if (prev->next == NULL) return URL_FAIL;
        }
        return URL_SUCC;
    }
}

/* writes the contents of a list in a file */
int urllist_write(int fd, URLList* list) {
    URLNode* node = list->head;
    while (node != NULL) {
        if (urlnode_write(fd, node) == URL_FAIL) return URL_FAIL;
        node = node->next;
    }
    return URL_SUCC;
}
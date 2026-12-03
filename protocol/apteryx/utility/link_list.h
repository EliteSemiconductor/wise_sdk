#ifndef  __LINK_LIST_H 
#define __LINK_LIST_H

#include <stdint.h>

#define LIST_NO_ERR         0
#define LIST_ERR            (-1)

typedef struct _list_node
{
    struct _list_node* prev;
    struct _list_node* next;
    void* data;
} ST_LINK_NODE_T;

typedef ST_LINK_NODE_T ST_LINK_LIST_T;

typedef uint8_t (*NODE_FILTER_PROC)(ST_LINK_NODE_T* node, void* filterParam);

ST_LINK_NODE_T* link_list_new_node(void* data);
void link_list_add_node(ST_LINK_LIST_T** hList, ST_LINK_NODE_T* node);
int link_list_add_data(ST_LINK_LIST_T** hList, void* data);
void* link_list_head_data(ST_LINK_LIST_T** hList);
ST_LINK_NODE_T* link_list_search_first(ST_LINK_LIST_T** hList, NODE_FILTER_PROC filterProc, void* filterParam);
void link_list_remove_node(ST_LINK_LIST_T** hList, ST_LINK_NODE_T* node);

void debug_link_list(ST_LINK_LIST_T** hList);
#endif

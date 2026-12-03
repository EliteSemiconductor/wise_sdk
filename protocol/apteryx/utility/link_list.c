#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "link_list.h"


void debug_link_list(ST_LINK_LIST_T** hList)
{
    ST_LINK_NODE_T* pNode = *hList;
    int index = 0;
    
    if(!pNode)
    {
        printf("empty list %p\n", *hList);
        return;
    }
    
    while(pNode)
    {
        printf("%d %p data=%p prev=%p next=%p\n", index, pNode, pNode->data, pNode->prev, pNode->next);
        pNode = pNode->next;
    }
}


ST_LINK_NODE_T* link_list_new_node(void* data)
{
    ST_LINK_NODE_T* node = malloc(sizeof(ST_LINK_NODE_T));

    if(node)
    {
        memset(node, 0, sizeof(ST_LINK_NODE_T));
        node->data = data;
    }
    
    return node;
}

void link_list_add_node(ST_LINK_LIST_T** hList, ST_LINK_NODE_T* node)
{
    ST_LINK_NODE_T* pTailNode = *hList;
        
    if(*hList == NULL)
        *hList = node;
    else
    {
        while(pTailNode->next)
            pTailNode = pTailNode->next;

        pTailNode->next = node;
        node->prev = pTailNode;
        node->next = NULL;
    }
}

int link_list_add_data(ST_LINK_LIST_T** hList, void* data)
{
    ST_LINK_NODE_T *newNode = NULL;

    if(!data)
        return LIST_ERR;

    newNode = (ST_LINK_NODE_T*)malloc(sizeof(ST_LINK_NODE_T));
    if(!newNode)
        return LIST_ERR;

    memset(newNode, 0, sizeof(ST_LINK_NODE_T));

    newNode->data = data;
    link_list_add_node(hList, newNode);

    return LIST_NO_ERR;
}

void* link_list_head_data(ST_LINK_LIST_T** hList)
{
    if(*hList == NULL)
        return NULL;

    return (*hList)->data;
}

ST_LINK_NODE_T* link_list_search_first(ST_LINK_LIST_T** hList, NODE_FILTER_PROC filterProc, void* filterParam)
{
    ST_LINK_NODE_T* pNode = *hList;

    if(!filterProc)
        return NULL;

    while(pNode)
    {
        if(1 == (filterProc)(pNode, filterParam))
        {
            return pNode;
        }

        pNode = pNode->next;
    }

    return NULL;
}

void link_list_remove_node(ST_LINK_LIST_T** hList, ST_LINK_NODE_T* node)
{
    ST_LINK_NODE_T* pNode = *hList;
    
    while(pNode)
    {
        if(pNode == node)
        {
            ST_LINK_NODE_T* pPrev = NULL;
            ST_LINK_NODE_T* pNext = NULL;

            if(!pNode->prev)
            {
                pNext = pNode->next;

                if(pNext)
                    pNext->prev = NULL;
                *hList = pNext;
            }
            else
            {
                pPrev = pNode->prev;
                pNext = pNode->next;

                pPrev->next = pNext;
                pNext->prev = pPrev;
            }

            free(pNode);
            return;
        }

        pNode = pNode->next;
    }
}


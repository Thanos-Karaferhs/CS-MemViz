#include <stdio.h>
#include <stdlib.h>

typedef struct Node
{
  int data;
  struct Node *next;
} Node;

typedef struct List
{
  Node *head;
  size_t length;
} List;

// Adds a node at the start of the list, so the last value added becomes the head.
void push(List *list, int data)
{
  Node *node = (Node *)malloc(sizeof(Node));
  if (node == NULL)
    return;
  node->data = data;
  node->next = list->head;

  list->head = node;
  list->length++;
}

int main()
{
  List *my_list = (List *)malloc(sizeof(List));
  if (my_list == NULL)
    return 1;
  my_list->head = NULL;
  my_list->length = 0;

  push(my_list, 42);
  push(my_list, 7);
  push(my_list, 15);

  printf("List created with length %zu and first value %d\n", my_list->length, my_list->head->data);

  // Not part of the list: the visualizer shows it separately, under "Other blocks".
  int *x = (int *)malloc(5 * sizeof(int));
  if (x != NULL)
    x[0] = 99;
  return 0;
}

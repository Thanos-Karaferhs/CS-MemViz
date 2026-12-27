#include <stdio.h>
#include <stdlib.h>
// last
#include "tracker2nd.h"

typedef struct TreeNode
{
  int data;
  struct TreeNode *left;
  struct TreeNode *right;
} TreeNode;

TreeNode *insert(TreeNode *root, int data)
{
  if (root == NULL)
  {
    TreeNode *node = (TreeNode *)malloc(sizeof(TreeNode));
    if (node == NULL)
      return NULL;
    node->data = data;
    node->left = NULL;
    node->right = NULL;
    return node;
  }

  if (data < root->data)
    root->left = insert(root->left, data);
  else if (data > root->data)
    root->right = insert(root->right, data);
  return root;
}

void print_in_order(const TreeNode *root)
{
  if (root == NULL)
    return;
  print_in_order(root->left);
  printf("%d ", root->data);
  print_in_order(root->right);
}

void free_tree(TreeNode *root)
{
  if (root == NULL)
    return;
  free_tree(root->left);
  free_tree(root->right);
  free(root);
}

int main()
{
  int values[] = {50, 30, 70, 20, 40, 60, 80, 65};
  TreeNode *root = NULL;

  for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++)
    root = insert(root, values[i]);

  print_in_order(root);
  printf("\n");

  // Free only the left side: the visualizer shows the rest of the tree as leaked.
  // Replace these two lines with free_tree(root); to see a clean run.
  free_tree(root->left);
  root->left = NULL;

  return 0;
}

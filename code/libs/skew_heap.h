#ifndef __LIBS_SKEW_HEAP_H__
#define __LIBS_SKEW_HEAP_H__

struct skew_heap_entry {
     struct skew_heap_entry *parent, *left, *right;
};  //核心结构体

//普通二叉堆通常使用数组保存一棵完全二叉树，插入新节点时，将它放在数组末尾，再不断与父节点进行比较，必要时交换。
//删除堆顶时，将最后一个节点移动到根节点的位置，再不断将它与较小的子节点交换，使其向下移动。

//由于完全二叉树的高度为 (Olog n)，所以插入和删除最小值都可以在 O(log n) 时间内完成。
//这一设计的特点是需要同时维护：堆序性质，完全二叉树的形态。

//斜堆（Skew Heap）是一种满足堆序性质的二叉树，但是不要求维持完全二叉树的形态。

typedef struct skew_heap_entry skew_heap_entry_t;

typedef int(*compare_f)(void *a, void *b);

static inline void skew_heap_init(skew_heap_entry_t *a) __attribute__((always_inline));
static inline skew_heap_entry_t *skew_heap_merge(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp);
static inline skew_heap_entry_t *skew_heap_insert(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp) __attribute__((always_inline));
static inline skew_heap_entry_t *skew_heap_remove(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp) __attribute__((always_inline));

static inline void
skew_heap_init(skew_heap_entry_t *a)  //全部设置为NULL
{
     a->left = a->right = a->parent = NULL;
}

/*
我们只需要比较两棵树的根节点，就可以确定新堆的根节点。
如何将 B 中的所有节点连接到 A 的根节点下面，同时维持堆序。

斜堆采用以下规则：
1. 比较两个根节点，选择较小的根作为新根。
2. 将较小根的右子堆与另一棵堆递归合并。
3. 交换新根的左右子树。
4. 返回新根。
*/
static inline skew_heap_entry_t *
skew_heap_merge(skew_heap_entry_t *a, skew_heap_entry_t *b,
                compare_f comp)
{
     if (a == NULL) return b;
     else if (b == NULL) return a;
     
     skew_heap_entry_t *l, *r;
     if (comp(a, b) == -1)  //a<b
     {
          r = a->left;  //a当根节点,保留左树
          l = skew_heap_merge(a->right, b, comp); //右树和b进行merge
          
          a->left = l;
          a->right = r; //交换左右子树
          if (l) l->parent = a;

          /*
          交换之后，刚刚进行递归合并的子树被移动到了左侧。
          下一次合并时，又会从当前右侧子树开始递归，从而使递归路径随着操作不断调整。
          这就是斜堆的自调整机制。
          */
          return a;
     }
     else //a>=b
     {
          r = b->left;
          l = skew_heap_merge(a, b->right, comp);
          
          b->left = l;
          b->right = r;
          if (l) l->parent = b;

          return b;
     }
}

static inline skew_heap_entry_t *
skew_heap_insert(skew_heap_entry_t *a, skew_heap_entry_t *b,
                 compare_f comp)
{
     skew_heap_init(b);
     return skew_heap_merge(a, b, comp);
}

static inline skew_heap_entry_t *
skew_heap_remove(skew_heap_entry_t *a, skew_heap_entry_t *b,
                 compare_f comp)
/*
1. 找到被删除节点的父节点。
2. 合并被删除节点的左右子堆。
3. 将合并后的子堆接到父节点原来的位置。
*/
{
     skew_heap_entry_t *p   = b->parent;
     skew_heap_entry_t *rep = skew_heap_merge(b->left, b->right, comp);   //合并被删除节点的左右子树
     if (rep) rep->parent = p;  //合并后的子树接上父节点
     
     if (p) //设置父节点的对应的孩子节点。
     {
          if (p->left == b)
               p->left = rep;
          else p->right = rep;
          return a;
     }
     else return rep;
}

#endif    /* !__LIBS_SKEW_HEAP_H__ */

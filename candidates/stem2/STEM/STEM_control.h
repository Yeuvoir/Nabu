
#include "../utils/hash.h"
#include "XBSS_control.h"
#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

struct PartitionTreeNode {
  vector<int> index;
  bool isLeaf = false;
  shared_ptr<PartitionTreeNode> left;
  shared_ptr<PartitionTreeNode> right;

  int indices = -1;

  PartitionTreeNode(const vector<int> &idx, bool isLf)
      : index(idx), left(nullptr), right(nullptr), isLeaf(isLf) {}
};

template <class K, class V> class STEM_Control {

public:
  int num_set;
  vector<XBSS_control<K, V>> controlXBSS_Set;
  vector<vector<uint64_t>> set;
  vector<int> indexes;
  shared_ptr<PartitionTreeNode> treeRoot;
  vector<int> nextIndexTrue;
  vector<int> nextIndexFalse;
  // int totalCR = 0;
  int totalXBSS = 0;
  int threshold;
  uint64_t startIndex = 0;

  uint64_t seed1;
  uint64_t seed2;

  Hasher64<K> hashA;
  Hasher64<K> hashB;

  vector<bool> othelloRebuild;

  vector<vector<uint64_t>> left_elements, right_elements;

public:
  explicit STEM_Control(int set_num, vector<vector<uint64_t>> &set,
                                   vector<int> &indexes) {

    num_set = set_num;
    this->set = set;
    this->indexes = indexes;
    // threshold = pow(2, 7);

    seed1 = uint64_t((uint64_t(InputBase::rand()) << 32) + InputBase::rand());
    seed2 = uint64_t((uint64_t(InputBase::rand()) << 32) + InputBase::rand());

    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
    for(int i = 0; i < set_num - 1; i++){
      othelloRebuild.push_back(false);
    }
  }

  void addBatchUpdate(int index, uint64_t key) { set[index].push_back(key); }

   
  shared_ptr<PartitionTreeNode>
  buildPartitionTree(const vector<vector<uint64_t>> &multiple_set,
                     const vector<int> &indexes) {

    if (indexes.size() <= 1) {
      return make_shared<PartitionTreeNode>(indexes, true);
    }

    shared_ptr<PartitionTreeNode> node =
        make_shared<PartitionTreeNode>(indexes, false);

    vector<pair<int, int>> sizeIndex;
    for (int idx : indexes) {
      sizeIndex.push_back({multiple_set[idx].size(), idx});
    }

    sort(sizeIndex.begin(), sizeIndex.end());

    int splitPoint = (indexes.size()) / 2;
    // int splitPoint = 1;

    vector<int> smallerHalfIndexes, largerHalfIndexes;

    for (int i = 0; i < splitPoint; i++) {
      smallerHalfIndexes.push_back(sizeIndex[i].second);
    }

    for (int i = splitPoint; i < sizeIndex.size(); i++) {
      largerHalfIndexes.push_back(sizeIndex[i].second);
    }

    if (!smallerHalfIndexes.empty()) {
      node->left = buildPartitionTree(multiple_set, smallerHalfIndexes);
    }

    if (!largerHalfIndexes.empty()) {
      node->right = buildPartitionTree(multiple_set, largerHalfIndexes);
    }

    return node;
  }

  void buildSTEM(const vector<vector<uint64_t>> &multiple_set) {
    bool success = false;
    while (!success) {
      try {
        controlXBSS_Set.clear();
        startIndex = 0;

        _buildSTEM(multiple_set);
        success = true;
      } catch (const runtime_error &e) {
        std::cerr << "Build failed. Retrying... Reason: " << e.what()
                  << std::endl;
      }
    }
  }


  void _buildSTEM(const vector<vector<uint64_t>> &multiple_set) {
    if (!treeRoot)
      return;
    controlXBSS_Set.clear();
    stack<shared_ptr<PartitionTreeNode>> s;
    s.push(treeRoot);
    int indices = 0;

    while (!s.empty()) {
      shared_ptr<PartitionTreeNode> node = s.top();
      s.pop();

      vector<uint64_t> smallHalfKey = {}, largeHalfKey = {};
       

      
      if (node->left) {
        for (int idx : node->left->index) {
          smallHalfKey.insert(smallHalfKey.end(), multiple_set[idx].begin(),
                              multiple_set[idx].end());
        }
        s.push(node->left);
      }

      if (node->right) {
        for (int idx : node->right->index) {
          largeHalfKey.insert(largeHalfKey.end(), multiple_set[idx].begin(),
                              multiple_set[idx].end());
        }
        s.push(node->right);
      }
      
      if (node->left != NULL && node->right != NULL) {
        node->indices = indices;
        cout << "------------------Node #" << node->indices
             << " set index contains: [";
        indices++;
        for (size_t j = 0; j < node->index.size(); j++) {
          cout << node->index[j];
          if (j < node->index.size() - 1)
            cout << ", ";
        }
        cout << "]-----------------" << endl;

        cout << "small half size: " << smallHalfKey.size() << endl;
        cout << "Large half size: " << largeHalfKey.size() << endl;

        bool check = false;
        XBSS_control<K, V> xbss_control;
        // while (!check) {
        xbss_control.init(smallHalfKey.size(), largeHalfKey.size(), seed1,
                          seed2, startIndex);
        if (xbss_control.batch_insert_XBSS(smallHalfKey, largeHalfKey,
                                         startIndex) == true) {
        }
        check = xbss_control.check(smallHalfKey, largeHalfKey);
        if (!check) {

          seed1 = uint64_t(InputBase::rand());
          seed2 = uint64_t(InputBase::rand());

          throw std::runtime_error(
              "Check failed. Need to rebuild entire tree.");
        }
        // cout << "XBSS Control CBF startIndex: " << xbss_control.cbf.startIndex
        //      << endl;
        // cout << "XBSS Control othello index: " << xbss_control.othello.indexA
        //      << " " << xbss_control.othello.indexB << endl;
        controlXBSS_Set.push_back(xbss_control);
        // cout << "total xbss: " << controlXBSS_Set.size() << endl;
      } else {
        node->indices = node->index[0];
      }
    }

    totalXBSS = controlXBSS_Set.size();
  }

  inline void createMap() {
    nextIndexTrue.resize(controlXBSS_Set.size(), 1000);
    nextIndexFalse.resize(controlXBSS_Set.size(), 1000);
    if (!treeRoot)
      return;

    stack<shared_ptr<PartitionTreeNode>> s;
    s.push(treeRoot);
    while (!s.empty()) {

      shared_ptr<PartitionTreeNode> node = s.top();
      s.pop();

      if (node->left) {
        s.push(node->left);
      }
      if (node->right) {
        s.push(node->right);
      }

      if (node->isLeaf == false) {
        if (node->left->isLeaf == false) {
          nextIndexTrue[node->indices] = node->left->indices;
        } else {
          // nextIndexTrue[node->indices] = node->left->indices + totalCR;
          nextIndexTrue[node->indices] = node->left->indices + totalXBSS;
        }
        if (node->right->isLeaf == false) {
          nextIndexFalse[node->indices] = node->right->indices;
        } else {
          // nextIndexFalse[node->indices] = node->right->indices + totalCR;
          nextIndexFalse[node->indices] = node->right->indices + totalXBSS;
        }
      }
    }
  }

  bool areTreesEqual(const std::shared_ptr<PartitionTreeNode> &root1,
                     const std::shared_ptr<PartitionTreeNode> &root2,
                     int &firstDiffIndex) {

    stack<shared_ptr<PartitionTreeNode>> stack1, stack2;
    stack1.push(root1->right);
    stack2.push(root2->right);
    int count = 0;
    while (!stack1.empty()) {
      shared_ptr<PartitionTreeNode> node1 = stack1.top();
      shared_ptr<PartitionTreeNode> node2 = stack2.top();
      stack1.pop();
      stack2.pop();
      if (node1->left != NULL && node1->right != NULL) {
        if (node1->index != node2->index) {
          firstDiffIndex = count;
          return false;
        }
        count++;
      }

      if (node1->left) {
        stack1.push(node1->left);
        stack2.push(node2->left);
      }

      if (node1->right) {
        stack1.push(node1->right);
        stack2.push(node2->right);
      }
    }
    return true;
  }

  void dynamicInsertion(int index, uint64_t key) {
    set[index].push_back(key);
    shared_ptr<PartitionTreeNode> newTreeRoot;
    newTreeRoot = buildPartitionTree(set, indexes);
    int firstDiff = -1;
    int currentIndex = 0;
    std::shared_ptr<PartitionTreeNode> firstDiffNode = nullptr;
    areTreesEqual(treeRoot, newTreeRoot, firstDiff);

    uint64_t startIndex = 0;
    cout << "first diff: " << firstDiff << endl;
    if (firstDiff == 0) {
      treeRoot = newTreeRoot;
      _buildSTEM(set);
    } else {

      vector<uint64_t> smallHalfKey = {}, largeHalfKey = {};
      for (int idx : treeRoot->left->index) {
        smallHalfKey.insert(smallHalfKey.end(), set[idx].begin(),
                            set[idx].end());
      }

      for (int idx : treeRoot->right->index) {
        largeHalfKey.insert(largeHalfKey.end(), set[idx].begin(),
                            set[idx].end());
      }
      newTreeRoot->indices = 0;
       
      controlXBSS_Set[0].init(smallHalfKey.size(), largeHalfKey.size(), seed1,
                              seed2, startIndex);
      if (controlXBSS_Set[0].batch_insert_XBSS(smallHalfKey, largeHalfKey,
                                             startIndex) == true) {
        cout << "xbss tracker build" << endl;
      }
      bool check = controlXBSS_Set[0].check(smallHalfKey, largeHalfKey);
      if (!check) {

        seed1 = uint64_t(InputBase::rand());
        seed2 = uint64_t(InputBase::rand());

        throw std::runtime_error("Check failed. Need to rebuild entire tree.");
      }
       
      if (newTreeRoot->left->left && newTreeRoot->left->right) {
         
        // for(int val: newTreeRoot->left->index)
        //   cout<<val<<" ";
        if (std::find(newTreeRoot->left->index.begin(),
                      newTreeRoot->left->index.end(),
                      index) != newTreeRoot->left->index.end()) {

          cout << "at left" << endl;
           
          int temp_indices = 1;
          stack<shared_ptr<PartitionTreeNode>> stack, newStack;
          stack.push(treeRoot->right);
          newStack.push(newTreeRoot->right);
          while (!stack.empty()) {
            shared_ptr<PartitionTreeNode> node = stack.top();
            shared_ptr<PartitionTreeNode> newNode = newStack.top();
            stack.pop();
            newStack.pop();
            if (node->left != NULL && node->right != NULL) {
              startIndex =
                  controlXBSS_Set[node->indices].updateIndex(startIndex);
              newNode->indices = temp_indices;
              temp_indices++;
            }

            if (node->left) {
              stack.push(node->left);
              newStack.push(newNode->left);
            }

            if (node->right) {
              stack.push(node->right);
              newStack.push(newNode->right);
            }
          }

          // update left subtree
          stack.push(newTreeRoot->left);
          while (!stack.empty()) {
            shared_ptr<PartitionTreeNode> node = stack.top();
            stack.pop();

            vector<uint64_t> smallHalfKey = {}, largeHalfKey = {};

            if (node->left) {
              for (int idx : node->left->index) {
                smallHalfKey.insert(smallHalfKey.end(), set[idx].begin(),
                                    set[idx].end());
              }
              stack.push(node->left);
            }

            if (node->right) {
              for (int idx : node->right->index) {
                largeHalfKey.insert(largeHalfKey.end(), set[idx].begin(),
                                    set[idx].end());
              }
              stack.push(node->right);
            }

            if (node->left != NULL && node->right != NULL) {
              node->indices = temp_indices;
              temp_indices++;
              controlXBSS_Set[node->indices].init(smallHalfKey.size(),
                                                  largeHalfKey.size(), seed1,
                                                  seed2, startIndex);
              if (controlXBSS_Set[node->indices].batch_insert_XBSS(
                      smallHalfKey, largeHalfKey, startIndex) == true) {
                cout << "xbss tracker build" << endl;
              }
              bool check = controlXBSS_Set[node->indices].check(smallHalfKey,
                                                                largeHalfKey);
              if (!check) {
                seed1 = uint64_t(InputBase::rand());
                seed2 = uint64_t(InputBase::rand());

                throw std::runtime_error(
                    "Check failed. Need to rebuild entire tree.");
              }
              // cout << "done first round" << endl;
            } else {
              node->indices = node->index[0];
            }
          }
        } else {  
          cout << "at right" << endl;
          stack<shared_ptr<PartitionTreeNode>> stack, newStack;
          stack.push(newTreeRoot->right);

          int temp_indices = 1;

          while (!stack.empty()) {
            shared_ptr<PartitionTreeNode> node = stack.top();
            stack.pop();

            vector<uint64_t> smallHalfKey = {}, largeHalfKey = {};

            if (node->left) {
              for (int idx : node->left->index) {
                smallHalfKey.insert(smallHalfKey.end(), set[idx].begin(),
                                    set[idx].end());
              }
              stack.push(node->left);
            }

            if (node->right) {
              for (int idx : node->right->index) {
                largeHalfKey.insert(largeHalfKey.end(), set[idx].begin(),
                                    set[idx].end());
              }
              stack.push(node->right);
            }

            if (node->left != NULL && node->right != NULL) {
              node->indices = temp_indices;
              temp_indices++;

              controlXBSS_Set[node->indices].init(smallHalfKey.size(),
                                                  largeHalfKey.size(), seed1,
                                                  seed2, startIndex);
              if (controlXBSS_Set[node->indices].batch_insert_XBSS(
                      smallHalfKey, largeHalfKey, startIndex) == true) {
                cout << "XBSS tracker build" << endl;
              }
              bool check = controlXBSS_Set[node->indices].check(smallHalfKey,
                                                                largeHalfKey);
              if (!check) {
                seed1 = uint64_t(InputBase::rand());
                seed2 = uint64_t(InputBase::rand());

                throw std::runtime_error(
                    "Check failed. Need to rebuild entire tree.");
              }

              // cout << "done first round" << endl;
            } else {
              node->indices = node->index[0];
            }
          }

           
          stack.push(treeRoot->left);
          newStack.push(newTreeRoot->left);
          while (!stack.empty()) {
            shared_ptr<PartitionTreeNode> node = stack.top();
            shared_ptr<PartitionTreeNode> newNode = stack.top();
            stack.pop();
            newStack.pop();
            if (node->left != NULL && node->right != NULL) {
              startIndex =
                  controlXBSS_Set[node->indices].updateIndex(startIndex);
              newNode->indices = temp_indices;
              temp_indices++;
            }

            if (node->left) {
              stack.push(node->left);
              newStack.push(newNode->left);
            }

            if (node->right) {
              stack.push(node->right);
              newStack.push(newNode->right);
            }
          }
        }
      }
      treeRoot = newTreeRoot;
    }
  }


  void batchInsertion(vector<pair<K, V>> kv_batch) {
    vector<vector<pair<K, V>>> toInsert;
    toInsert.resize(num_set - 1);
    for (const auto &kv : kv_batch) {
      set[kv.second].push_back(kv.first);
      stack<shared_ptr<PartitionTreeNode>> stack;
      stack.push(treeRoot);
      while (!stack.empty()) {
        shared_ptr<PartitionTreeNode> node = stack.top();
        stack.pop();
        // cout << "node indices: " << node->indices << endl;
        if (node->left != NULL && node->right != NULL) {

          if (std::find(node->left->index.begin(), node->left->index.end(),
                        kv.second) != node->left->index.end()) {
            // cout << "at left" << " " << node->indices << endl;
            toInsert[node->indices].push_back(pair<K, V>(kv.first, 1));
            stack.push(node->left);
          } else {
            // cout << "at right" << " " << node->indices << endl;
            toInsert[node->indices].push_back(pair<K, V>(kv.first, 0));
            stack.push(node->right);
          }
        }
      }
    }

    for (int i = 0; i < num_set - 1; i++) {
      if (toInsert[i].size() != 0) {
        controlXBSS_Set[i].batch_insert_BF(toInsert[i]);
      }
    }

    for (int i = 0; i < num_set - 1; i++) {
      if (toInsert[i].size() != 0) {
        vector<uint32_t> flipped_indexes =
            controlXBSS_Set[i].batch_insert_othello(toInsert[i]);
        if (flipped_indexes.size() == 1 && flipped_indexes[0] == 0xffffffff) {
          startIndex++;
          controlXBSS_Set[i].rebuild_othello(startIndex);
        }
      }
    }
  }

  void batchRemove(vector<pair<K, V>> kv_batch) {
    vector<vector<pair<K, int>>> toRemove;
    toRemove.resize(num_set - 1);
    for (const auto &kv : kv_batch) {
      //set[kv.second].push_back(kv.first);
      stack<shared_ptr<PartitionTreeNode>> stack;
      stack.push(treeRoot);
      while (!stack.empty()) {
        shared_ptr<PartitionTreeNode> node = stack.top();
        stack.pop();
        // cout << "node indices: " << node->indices << endl;
        if (node->left != NULL && node->right != NULL) {

          if (std::find(node->left->index.begin(), node->left->index.end(),
                        kv.second) != node->left->index.end()) {
            //cout << "at left" << " " << node->indices << endl;
            toRemove[node->indices].push_back(make_pair(kv.first, 1));
            stack.push(node->left);
          } else {
            // cout << "at right" << " " << node->indices << endl;
            toRemove[node->indices].push_back(make_pair(kv.first, 0));
            stack.push(node->right);
          }
        }
      }
    }

    for (int i = 0; i < num_set - 1; i++) {
      if (toRemove[i].size() != 0) {
        controlXBSS_Set[i].batch_delete_BF(toRemove[i]);
      }
    }

    for (int i = 0; i < num_set - 1; i++) {
      if (toRemove[i].size() != 0) {
        
        vector<uint32_t> flipped_indexes = controlXBSS_Set[i].batch_delete_othello();
        if (flipped_indexes.size() == 1 && flipped_indexes[0] == 0xffffffff) {
          startIndex++;
          controlXBSS_Set[i].rebuild_othello(startIndex);
          othelloRebuild[i] = true;
        }
      }
    }
  }
};
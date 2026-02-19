#ifndef MESSAGE_STORE_HPP
#define MESSAGE_STORE_HPP

#include <cstring>
#include <iostream>
#include <pthread.h> 

class MessageStore {
  private:
    static const int MAX_MESSAGES = 100;
    static const int MAX_MSG_LEN = 256;

    char messages[MAX_MESSAGES][MAX_MSG_LEN];
    int count;
    int next_index;
    mutable pthread_mutex_t lock; 

  public:
    // Constructor
    MessageStore() : count(0), next_index(0) {
        pthread_mutex_init(&lock, NULL);
    }

    // Destructor
    ~MessageStore() {
        pthread_mutex_destroy(&lock);
    }

    MessageStore(const MessageStore &) = delete;
    MessageStore &operator=(const MessageStore &) = delete;

    void addMessage(const char *msg) {
        pthread_mutex_lock(&lock);

        std::strncpy(messages[next_index], msg, MAX_MSG_LEN - 1);
        messages[next_index][MAX_MSG_LEN - 1] = '\0'; 

        next_index = (next_index + 1) % MAX_MESSAGES;
        
        if (count < MAX_MESSAGES) {
            count++;
        }

        pthread_mutex_unlock(&lock);
    }

    bool getLatestMessage(char *buf, int buf_size) {
        pthread_mutex_lock(&lock);
        if (count == 0) {
            pthread_mutex_unlock(&lock);
            return false;
        }

        int last_idx = (next_index - 1 + MAX_MESSAGES) % MAX_MESSAGES;
        strncpy(buf, messages[last_idx], buf_size - 1);
        buf[buf_size - 1] = '\0';

        pthread_mutex_unlock(&lock);
        return true;
    }

    int getMessageCount() const {
        
        pthread_mutex_lock(&lock);
        int current_count = count;
        pthread_mutex_unlock(&lock);
        return current_count;
    }

    void printAll() const {
        pthread_mutex_lock(&lock);
        std::cout << "=== Meddelanden (" << count << " st) ===" << std::endl;
        
        int total = (count < MAX_MESSAGES) ? count : MAX_MESSAGES;
        int start = (count < MAX_MESSAGES) ? 0 : next_index;
            
        for (int i = 0; i < total; i++) {
            int idx = (start + i) % MAX_MESSAGES;
            std::cout << " [" << i + 1 << "] " << messages[idx] << std::endl;
        }
        pthread_mutex_unlock(&lock);
    }
};

#endif MESSAGE_STORE_HPP //water you doing
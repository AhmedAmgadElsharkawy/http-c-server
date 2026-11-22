#ifndef UTILS_H
#define UTILS_H

/**
 * @brief 
 *      it parses string to long and detect the invalid char, empty space or overflow if there
 *
 * @param s
 *            the string to be parsed
 * @param out
 *             pointer to the number after being parsed
 *
 * @retval 0
 *         for invalid char, empty space or overflow
 * @retval 1
 *         parsing is done successfully
 */
int parse_lnum(const char *s, long *out);

#endif

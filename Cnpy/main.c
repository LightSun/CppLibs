#include <stdio.h>


/*
cv::Mat loadNpyFileF(const std::string& f, int row, int col){
    auto arr = cnpy::npy_load(f);
//    for(int i = 0 ; i < 15 ; ++i){
//        printf("npy: i = %d, val = %g\n", i, arr.data<float>()[i]);
//    }
    for(auto& s : arr.shape){
        printf("loadNpyFileF >> s = %ld\n", s);
    }
    printf("\n");
    int cnt = row * col;
    MED_ASSERT(cnt == (int)arr.num_vals);
    return cv::Mat(row, col, CV_32F, arr.data<float>()).clone();
}
 */
int main()
{
    printf("Hello World!\n");
    return 0;
}
